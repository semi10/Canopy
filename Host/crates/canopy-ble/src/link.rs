//! The tray app's lasting connection to the C6: it finds the C6 this computer is paired
//! with, connects, sets its clock, keeps the copy of the log up to date, and starts over
//! when the connection is lost. Everything it knows is in one [`Snapshot`].

use std::convert::Infallible;
use std::future::Future;
use std::path::Path;
use std::sync::Mutex;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use btleplug::api::Peripheral as _;
use canopy_proto::command::Command;
use canopy_proto::status::Flags;
use canopy_proto::{CommandResult, Settings, Status};
use tokio::sync::{mpsc, oneshot, watch};
use tokio::task::JoinHandle;
use tokio::time::{Instant, sleep};

use crate::log_store::Fetched;
use crate::{Error, Event, LogStore, Result, Session};

/// How long one search lasts.
const SEARCH: Duration = Duration::from_secs(15);

/// The C6 sends Status at least once a minute, except while the pump runs (75 s at most).
const QUIET: Duration = Duration::from_secs(180);

/// A connection that ends sooner counts as a failure, so the next try waits.
const SHORT: Duration = Duration::from_secs(30);

/// Records fetched at a time. Commands wait for at most this many.
const LOG_PART: u32 = 250;

/// After this many failures in a row to connect to a C6 that is there, it has probably
/// dropped this computer's bond.
const REFUSED_AFTER: u32 = 3;

/// The pause before another try, longer after each failure. Searching all the time would
/// disturb other Bluetooth devices.
fn pause(failures: u32) -> Duration {
    Duration::from_secs(match failures {
        0 => 0,
        1 => 2,
        2 => 5,
        3 => 10,
        _ => 30,
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Phase {
    /// Not found yet, or out of reach.
    Searching,
    /// A C6 is there, but this computer is not paired with it.
    NotPaired,
    Connecting,
    Connected,
}

/// The last values the C6 sent. They stay when the connection is lost.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Live {
    pub status: Status,
    pub settings: Settings,
    /// When `status` arrived: its ages and times to go count from here.
    pub at: SystemTime,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Snapshot {
    pub phase: Phase,
    /// `None`: nothing received since the program started.
    pub live: Option<Live>,
    /// The C6 is there but connecting keeps failing: pairing again probably helps.
    pub refused: bool,
    /// The last thing that went wrong, until it works again.
    pub problem: Option<String>,
    /// The newest record in this computer's copy of the log; 0 = none.
    pub log_newest: u32,
}

/// What the link needs from Bluetooth. The tests put a simulated C6 behind it.
pub trait Radio: Send + 'static {
    type Peer: Send + Sync;
    type Conn: Conn;
    /// A C6 that is there, and whether this computer is paired with it. A paired one is
    /// preferred.
    fn find(&mut self) -> impl Future<Output = Result<(Self::Peer, bool)>> + Send;
    fn pair(&mut self, peer: &Self::Peer) -> impl Future<Output = Result<()>> + Send;
    fn unpair(&mut self, peer: &Self::Peer) -> impl Future<Output = Result<()>> + Send;
    fn open(&mut self, peer: &Self::Peer) -> impl Future<Output = Result<Self::Conn>> + Send;
}

/// An open connection.
pub trait Conn: Send {
    /// Must lose nothing when dropped before it is done.
    fn next(&mut self, until: Instant) -> impl Future<Output = Result<Option<Event>>> + Send;
    fn command(&mut self, command: Command) -> impl Future<Output = Result<CommandResult>> + Send;
    fn update_log(
        &mut self,
        store: &mut LogStore,
        max: u32,
    ) -> impl Future<Output = Result<Fetched>> + Send;
    fn latest(&self) -> (Status, Settings);
    fn close(self) -> impl Future<Output = ()> + Send;
}

enum Request {
    Command(Command, oneshot::Sender<Result<CommandResult>>),
    Pair {
        again: bool,
        reply: oneshot::Sender<Result<()>>,
    },
    Retry,
}

/// The handle to the link, which runs in the background until [`Link::stop`].
pub struct Link {
    /// `None` once stopped: the worker ends when the last sender is gone.
    requests: Mutex<Option<mpsc::Sender<Request>>>,
    state: watch::Receiver<Snapshot>,
    task: Mutex<Option<JoinHandle<()>>>,
}

impl Link {
    /// Start it. The log copy is kept in `log`. Needs a tokio runtime.
    pub fn start(radio: impl Radio, log: &Path) -> Result<Self> {
        let store = LogStore::open(log)?;
        let first = Snapshot {
            phase: Phase::Searching,
            live: None,
            refused: false,
            problem: None,
            log_newest: store.last_seq(),
        };
        let (requests, incoming) = mpsc::channel(16);
        let (state_out, state) = watch::channel(first);
        let worker = Worker {
            radio,
            store,
            requests: incoming,
            state: state_out,
            pairing: None,
            open_failures: 0,
        };
        Ok(Self {
            requests: Mutex::new(Some(requests)),
            state,
            task: Mutex::new(Some(tokio::spawn(worker.run()))),
        })
    }

    /// The current snapshot, and a way to wait for the next.
    pub fn state(&self) -> watch::Receiver<Snapshot> {
        self.state.clone()
    }

    /// Send a command. [`Error::NotConnected`] at once if there is no connection.
    pub async fn command(&self, command: Command) -> Result<CommandResult> {
        let (reply, answer) = oneshot::channel();
        self.send(Request::Command(command, reply)).await?;
        answer.await.unwrap_or(Err(Error::NotConnected))
    }

    /// Pair with the C6, whose pairing window must be open. `again`: forget this
    /// computer's side of an old pairing first.
    pub async fn pair(&self, again: bool) -> Result<()> {
        let (reply, answer) = oneshot::channel();
        self.send(Request::Pair { again, reply }).await?;
        answer.await.unwrap_or(Err(Error::NotConnected))
    }

    /// Don't wait for the next try: look for the C6 now.
    pub async fn retry(&self) {
        let _ = self.send(Request::Retry).await;
    }

    /// Close the connection and end.
    pub async fn stop(&self) {
        drop(lock(&self.requests).take());
        let task = lock(&self.task).take();
        if let Some(task) = task {
            let _ = task.await;
        }
    }

    async fn send(&self, r: Request) -> Result<()> {
        let requests = lock(&self.requests).clone().ok_or(Error::NotConnected)?;
        requests.send(r).await.map_err(|_| Error::NotConnected)
    }
}

fn lock<T>(m: &Mutex<T>) -> std::sync::MutexGuard<'_, T> {
    m.lock().unwrap_or_else(std::sync::PoisonError::into_inner)
}

/// The link was told to stop.
struct Stopped;

struct Worker<R: Radio> {
    radio: R,
    store: LogStore,
    requests: mpsc::Receiver<Request>,
    state: watch::Sender<Snapshot>,
    /// A pairing asked for and not started yet.
    pairing: Option<(bool, oneshot::Sender<Result<()>>)>,
    /// Failures in a row to connect to a C6 that is there.
    open_failures: u32,
}

/// Wait for `work` while answering requests, which there is no connection for.
/// Told to stop, it hands what `work` still brings to `$late`, or drops it.
macro_rules! offline {
    ($self:ident, $work:expr) => {
        offline!($self, $work, |_work| {})
    };
    ($self:ident, $work:expr, |$left:ident| $late:expr) => {{
        let work = $work;
        tokio::pin!(work);
        loop {
            tokio::select! {
                done = &mut work => break done,
                r = $self.requests.recv() => match r {
                    Some(r) => { offline_request(r, &mut $self.pairing); }
                    None => {
                        let $left = work;
                        $late;
                        return Err(Stopped);
                    }
                },
            }
        }
    }};
}

/// Whether the link should look for the C6 at once.
fn offline_request(r: Request, pairing: &mut Option<(bool, oneshot::Sender<Result<()>>)>) -> bool {
    match r {
        Request::Command(_, reply) => {
            let _ = reply.send(Err(Error::NotConnected));
            false
        }
        Request::Pair { again, reply } => {
            *pairing = Some((again, reply));
            true
        }
        Request::Retry => true,
    }
}

impl<R: Radio> Worker<R> {
    async fn run(mut self) {
        let Err(Stopped) = self.rounds().await;
    }

    /// Look for the C6 and stay connected to it, again and again.
    async fn rounds(&mut self) -> std::result::Result<Infallible, Stopped> {
        let mut failures = 0;
        loop {
            self.wait(pause(failures)).await?;
            let peer = match self.look().await? {
                Ok(peer) => peer,
                Err(e) => {
                    failures += 1;
                    // Not being there is no problem worth a message.
                    let problem =
                        (!matches!(e, Error::NotFound | Error::NotPaired)).then(|| e.to_string());
                    self.state.send_modify(|s| {
                        s.phase = match e {
                            Error::NotPaired => Phase::NotPaired,
                            _ => Phase::Searching,
                        };
                        s.problem = problem;
                    });
                    continue;
                }
            };
            self.state.send_modify(|s| s.phase = Phase::Connecting);
            let conn = match offline!(self, self.radio.open(&peer), |opening| {
                // Not closed, it would keep one of the C6's two connections.
                if let Ok(conn) = opening.await {
                    conn.close().await;
                }
            }) {
                Ok(conn) => conn,
                Err(e) => {
                    failures += 1;
                    self.open_failures += 1;
                    let refused = self.open_failures >= REFUSED_AFTER;
                    self.state.send_modify(|s| {
                        s.phase = Phase::Searching;
                        s.refused = refused;
                        s.problem = Some(e.to_string());
                    });
                    continue;
                }
            };
            self.open_failures = 0;
            let start = Instant::now();
            let ended = self.connected(conn).await;
            let e = ended?;
            failures = if start.elapsed() < SHORT {
                failures + 1
            } else {
                0
            };
            self.state.send_modify(|s| {
                s.phase = Phase::Searching;
                s.problem = Some(e.to_string());
            });
        }
    }

    /// Wait, unless something asks for the C6 at once.
    async fn wait(&mut self, time: Duration) -> std::result::Result<(), Stopped> {
        let until = sleep(time);
        tokio::pin!(until);
        while self.pairing.is_none() {
            tokio::select! {
                () = &mut until => break,
                r = self.requests.recv() => {
                    if offline_request(r.ok_or(Stopped)?, &mut self.pairing) {
                        break;
                    }
                }
            }
        }
        Ok(())
    }

    /// Find the C6 this computer is paired with, pairing first if asked to.
    async fn look(&mut self) -> std::result::Result<Result<R::Peer>, Stopped> {
        let found = offline!(self, self.radio.find());
        let Some((again, reply)) = self.pairing.take() else {
            return Ok(found.and_then(|(peer, paired)| {
                if paired {
                    Ok(peer)
                } else {
                    Err(Error::NotPaired)
                }
            }));
        };
        let result = match found {
            Err(e) => Err(e),
            Ok((peer, true)) if !again => Ok(peer),
            Ok((peer, paired)) => {
                let forgotten = if paired {
                    offline!(self, self.radio.unpair(&peer))
                } else {
                    Ok(())
                };
                match forgotten {
                    Ok(()) => offline!(self, self.radio.pair(&peer)).map(|()| peer),
                    Err(e) => Err(e),
                }
            }
        };
        Ok(match result {
            Ok(peer) => {
                self.open_failures = 0;
                self.state.send_modify(|s| s.refused = false);
                let _ = reply.send(Ok(()));
                Ok(peer)
            }
            Err(e) => {
                let phase = match e {
                    Error::NotFound => Error::NotFound,
                    _ => Error::NotPaired,
                };
                let _ = reply.send(Err(e));
                Err(phase)
            }
        })
    }

    /// Serve a connection until it ends. Returns why it did.
    async fn connected(&mut self, mut conn: R::Conn) -> std::result::Result<Error, Stopped> {
        self.state.send_modify(|s| {
            s.phase = Phase::Connected;
            s.refused = false;
            s.problem = None;
        });
        // Asked for while connecting, and no longer needed.
        if let Some((_, reply)) = self.pairing.take() {
            let _ = reply.send(Ok(()));
        }
        let r = self.serve(&mut conn).await;
        conn.close().await;
        match r {
            Ok(Stopped) => Err(Stopped),
            Err(e) => Ok(e),
        }
    }

    async fn serve(&mut self, conn: &mut R::Conn) -> Result<Stopped> {
        self.publish(conn);
        let refusal = set_time(conn).await?.refusal();
        self.note(refusal.map(|why| format!("The clock was not set: {why}")));
        // What the C6's newest record was when a fetch last found nothing more.
        let mut fetched_at = None;
        let mut heard = Instant::now();
        loop {
            self.publish(conn);
            let status = conn.latest().0;
            let behind = !status.flags.has(Flags::LOG_UNAVAILABLE)
                && status.log_newest.unwrap_or(0) != self.store.last_seq()
                && fetched_at != Some(status.log_newest);
            let request = if behind {
                match self.requests.try_recv() {
                    Ok(r) => Some(r),
                    Err(mpsc::error::TryRecvError::Disconnected) => return Ok(Stopped),
                    Err(mpsc::error::TryRecvError::Empty) => {
                        match conn.update_log(&mut self.store, LOG_PART).await {
                            Ok(Fetched { new: 0, .. }) => fetched_at = Some(status.log_newest),
                            Ok(_) => {}
                            // The C6 refused, or this computer could not write the file. The
                            // connection still works: try again when there is a new record.
                            Err(e @ (Error::Log(_) | Error::Io(_) | Error::LogFile(_))) => {
                                fetched_at = Some(status.log_newest);
                                self.note(Some(e.to_string()));
                            }
                            Err(e) => return Err(e),
                        }
                        heard = Instant::now();
                        None
                    }
                }
            } else {
                tokio::select! {
                    r = self.requests.recv() => match r {
                        Some(r) => Some(r),
                        None => return Ok(Stopped),
                    },
                    event = conn.next(heard + QUIET) => {
                        match event? {
                            Some(Event::Status(_)) => heard = Instant::now(),
                            Some(_) => {}
                            None => return Err(Error::Timeout("the C6's next status")),
                        }
                        None
                    }
                }
            };
            match request {
                Some(Request::Command(command, reply)) => {
                    let result = conn.command(command).await;
                    // Show what it changed before the caller hears that it is done.
                    self.publish(conn);
                    let failed = result.is_err();
                    let _ = reply.send(result);
                    if failed {
                        return Err(Error::Closed);
                    }
                }
                Some(Request::Pair { reply, .. }) => {
                    let _ = reply.send(Ok(()));
                }
                Some(Request::Retry) | None => {}
            }
        }
    }

    fn publish(&self, conn: &R::Conn) {
        let (status, settings) = conn.latest();
        let log_newest = self.store.last_seq();
        self.state.send_if_modified(|s| {
            let same = s.log_newest == log_newest
                && s.live
                    .as_ref()
                    .is_some_and(|l| l.status == status && l.settings == settings);
            if !same {
                s.log_newest = log_newest;
                let at = match &s.live {
                    Some(l) if l.status == status => l.at,
                    _ => SystemTime::now(),
                };
                s.live = Some(Live {
                    status,
                    settings,
                    at,
                });
            }
            !same
        });
    }

    fn note(&self, problem: Option<String>) {
        self.state.send_if_modified(|s| {
            let new = s.problem != problem;
            s.problem = problem;
            new
        });
    }
}

/// Set the C6's clock. The time goes in whole seconds: send it as one begins.
pub async fn set_time(conn: &mut impl Conn) -> Result<CommandResult> {
    let now = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default();
    let next = now.as_secs() + 1;
    sleep(Duration::from_secs(next) - now).await;
    conn.command(Command::SetTime(u32::try_from(next).unwrap_or(u32::MAX)))
        .await
}

/// The real thing.
#[derive(Default)]
pub struct Bluetooth {
    /// Kept: every new one opens another connection to the system's Bluetooth service.
    adapter: Option<btleplug::platform::Adapter>,
}

impl Radio for Bluetooth {
    type Peer = btleplug::platform::Peripheral;
    type Conn = Session;

    async fn find(&mut self) -> Result<(Self::Peer, bool)> {
        let adapter = match self.adapter.take() {
            Some(a) => a,
            None => crate::adapter().await.map_err(Error::or_switched_off)?,
        };
        let found = crate::find_paired(&adapter, SEARCH).await;
        // After any other error, such as Bluetooth switched off, start with a new one.
        if matches!(found, Ok(_) | Err(Error::NotFound)) {
            self.adapter = Some(adapter);
        }
        found.map_err(Error::or_switched_off)
    }

    async fn pair(&mut self, peer: &Self::Peer) -> Result<()> {
        crate::pairing::pair(peer.address()).await
    }

    async fn unpair(&mut self, peer: &Self::Peer) -> Result<()> {
        crate::pairing::unpair(peer.address()).await
    }

    async fn open(&mut self, peer: &Self::Peer) -> Result<Session> {
        Session::open(peer).await
    }
}

impl Conn for Session {
    async fn next(&mut self, until: Instant) -> Result<Option<Event>> {
        Session::next(self, until).await
    }

    async fn command(&mut self, command: Command) -> Result<CommandResult> {
        Session::command(self, command).await
    }

    async fn update_log(&mut self, store: &mut LogStore, max: u32) -> Result<Fetched> {
        store.update(self, max).await
    }

    fn latest(&self) -> (Status, Settings) {
        (self.status.clone(), self.settings)
    }

    async fn close(self) {
        Session::close(self).await;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use canopy_proto::command::Code;
    use canopy_proto::log::RawRecord;
    use canopy_proto::status::{Blockers, Pump};
    use std::path::PathBuf;
    use std::sync::{Arc, Mutex};

    /// A simulated C6 and this computer's Bluetooth.
    #[derive(Default)]
    struct Sim {
        there: bool,
        paired: bool,
        /// The C6 dropped the bond: opening fails, though this computer still has its side.
        bond_dropped: bool,
        /// The connection breaks at the next look at it.
        broken: bool,
        silent: bool,
        log: u32,
        /// How many records a fetch takes at most.
        largest_part: u32,
        done: Vec<&'static str>,
        searches: u32,
        open: u32,
    }

    #[derive(Clone)]
    struct Fake(Arc<Mutex<Sim>>);

    impl Fake {
        fn new(there: bool, paired: bool) -> Self {
            Self(Arc::new(Mutex::new(Sim {
                there,
                paired,
                ..Default::default()
            })))
        }
        fn with<T>(&self, f: impl FnOnce(&mut Sim) -> T) -> T {
            f(&mut self.0.lock().unwrap())
        }
        fn done(&self) -> Vec<&'static str> {
            self.with(|s| s.done.clone())
        }
    }

    impl Radio for Fake {
        type Peer = ();
        type Conn = FakeConn;
        async fn find(&mut self) -> Result<((), bool)> {
            self.with(|s| s.searches += 1);
            sleep(Duration::from_secs(1)).await;
            self.with(|s| {
                if s.there {
                    Ok(((), s.paired))
                } else {
                    Err(Error::NotFound)
                }
            })
        }
        async fn pair(&mut self, (): &()) -> Result<()> {
            self.with(|s| {
                s.done.push("pair");
                (s.paired, s.bond_dropped) = (true, false);
            });
            Ok(())
        }
        async fn unpair(&mut self, (): &()) -> Result<()> {
            self.with(|s| {
                s.done.push("unpair");
                s.paired = false;
            });
            Ok(())
        }
        async fn open(&mut self, (): &()) -> Result<FakeConn> {
            sleep(Duration::from_secs(1)).await;
            self.with(|s| {
                if s.bond_dropped {
                    return Err(Error::Timeout("connecting"));
                }
                s.done.push("open");
                s.open += 1;
                (s.broken, s.silent) = (false, false);
                Ok(())
            })?;
            Ok(FakeConn(self.clone()))
        }
    }

    struct FakeConn(Fake);

    impl Conn for FakeConn {
        async fn next(&mut self, until: Instant) -> Result<Option<Event>> {
            let start = Instant::now();
            loop {
                sleep(Duration::from_secs(5)).await;
                let (broken, silent) = self.0.with(|s| (s.broken, s.silent));
                if broken {
                    return Err(Error::Closed);
                }
                if Instant::now() >= until {
                    return Ok(None);
                }
                if !silent && start.elapsed() >= Duration::from_secs(20) {
                    return Ok(Some(Event::Status(self.latest().0)));
                }
            }
        }
        async fn command(&mut self, command: Command) -> Result<CommandResult> {
            self.0.with(|s| {
                s.done.push(match command {
                    Command::SetTime(_) => "time",
                    Command::StartWatering => "water",
                    _ => "other",
                });
                if s.broken {
                    return Err(Error::Closed);
                }
                Ok(CommandResult {
                    number: 1,
                    op: command.op(),
                    code: Code::OK,
                    setting: None,
                    limit: None,
                })
            })
        }
        async fn update_log(&mut self, store: &mut LogStore, max: u32) -> Result<Fetched> {
            sleep(Duration::from_secs(1)).await;
            let newest = self.0.with(|s| s.log);
            let from = store.last_seq() + 1;
            let part: Vec<RawRecord> = (from..=newest).take(max as usize).map(record).collect();
            self.0
                .with(|s| s.largest_part = s.largest_part.max(part.len() as u32));
            store.append(&part)?;
            Ok(Fetched {
                new: part.len() as u32,
                old_log: None,
            })
        }
        fn latest(&self) -> (Status, Settings) {
            let log = self.0.with(|s| s.log);
            let status = Status {
                percent: Some(70),
                millivolts: Some(1700),
                reading_age_s: Some(1),
                flags: Flags(0),
                blockers: Blockers(0),
                pump: Pump::Off,
                runs_24h: 0,
                pump_elapsed_ds: 0,
                pump_planned_ds: 0,
                next_hourly_s: 60,
                check_s: None,
                cal_count: 0,
                cal_wet: false,
                cal_code: 0,
                cal_mv: None,
                cal_spread_mv: 0,
                clock: None,
                uptime_s: 5,
                log_oldest: (log > 0).then_some(1),
                log_newest: (log > 0).then_some(log),
            };
            let settings = Settings {
                automatic: false,
                critical_pct: 55,
                per_day: 1,
                amount_ml: Some(30),
                flow_dml: 100,
                soak_min: 15,
                dry_mv: None,
                wet_mv: None,
            };
            (status, settings)
        }
        async fn close(self) {
            self.0.with(|s| s.open -= 1);
        }
    }

    /// A valid record with this number.
    fn record(seq: u32) -> RawRecord {
        let mut r = [0; 16];
        r[..4].copy_from_slice(&seq.to_le_bytes());
        r[12] = 1;
        let crc = canopy_proto::log::crc16(&r[..14]);
        r[14..].copy_from_slice(&crc.to_le_bytes());
        r
    }

    /// An empty folder for one test's log copy.
    struct Folder(PathBuf);

    impl Folder {
        fn new(name: &str) -> Self {
            let dir =
                std::env::temp_dir().join(format!("canopy-link-{name}-{}", std::process::id()));
            std::fs::create_dir_all(&dir).unwrap();
            Self(dir)
        }
        fn log(&self) -> PathBuf {
            self.0.join("log.bin")
        }
    }

    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    /// Wait until the snapshot is as wanted, at most `s` seconds of simulated time.
    async fn wait_for(link: &Link, s: u64, want: impl Fn(&Snapshot) -> bool) -> Snapshot {
        let mut state = link.state();
        tokio::time::timeout(Duration::from_secs(s), state.wait_for(|x| want(x)))
            .await
            .expect("in time")
            .unwrap()
            .clone()
    }

    #[tokio::test(start_paused = true)]
    async fn connects_sets_the_clock_and_fetches_the_log_in_parts() {
        let (dir, sim) = (Folder::new("start"), Fake::new(true, true));
        sim.with(|s| s.log = 600);
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        assert_eq!(link.state().borrow().phase, Phase::Searching);
        let s = wait_for(&link, 30, |s| s.log_newest == 600).await;
        assert_eq!(
            (s.phase, s.problem, s.refused),
            (Phase::Connected, None, false)
        );
        assert_eq!(s.live.unwrap().status.percent, Some(70));
        assert_eq!(sim.done(), ["open", "time"]);
        assert_eq!(sim.with(|s| s.largest_part), LOG_PART);
        // A record made later comes too.
        sim.with(|s| s.log = 601);
        wait_for(&link, 60, |s| s.log_newest == 601).await;
        link.stop().await;
        assert_eq!(sim.with(|s| s.open), 0); // closed, so the C6 has the place free
        assert_eq!(LogStore::open(&dir.log()).unwrap().last_seq(), 601);
    }

    #[tokio::test(start_paused = true)]
    async fn comes_back_after_a_lost_connection_and_keeps_the_last_values() {
        let (dir, sim) = (Folder::new("lost"), Fake::new(true, true));
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        wait_for(&link, 30, |s| s.phase == Phase::Connected).await;
        sleep(Duration::from_secs(100)).await;
        sim.with(|s| (s.there, s.broken) = (false, true));
        let s = wait_for(&link, 30, |s| s.phase == Phase::Searching).await;
        assert!(s.live.is_some());
        assert!(s.problem.is_some());
        let e = link.command(Command::StartWatering).await;
        assert!(matches!(e, Err(Error::NotConnected)));
        // Out of reach for an hour: searches now and then, not all the time.
        let before = sim.with(|s| s.searches);
        sleep(Duration::from_secs(3600)).await;
        assert!((100..130).contains(&(sim.with(|s| s.searches) - before)));
        assert_eq!(link.state().borrow().problem, None); // just not there
        sim.with(|s| s.there = true);
        wait_for(&link, 40, |s| s.phase == Phase::Connected).await;
        sleep(Duration::from_secs(2)).await; // the clock is set on a whole second
        assert_eq!(sim.done(), ["open", "time", "open", "time"]);
        link.stop().await;
    }

    #[tokio::test(start_paused = true)]
    async fn a_connection_gone_quiet_is_replaced() {
        let (dir, sim) = (Folder::new("quiet"), Fake::new(true, true));
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        wait_for(&link, 30, |s| s.phase == Phase::Connected).await;
        sleep(Duration::from_secs(1000)).await;
        assert_eq!(sim.with(|s| s.done.len()), 2); // still the first connection
        sim.with(|s| s.silent = true);
        wait_for(&link, 200, |s| s.phase == Phase::Searching).await;
        wait_for(&link, 30, |s| s.phase == Phase::Connected).await;
        assert_eq!(sim.with(|s| s.open), 1);
        link.stop().await;
    }

    #[tokio::test(start_paused = true)]
    async fn commands_reach_the_c6() {
        let (dir, sim) = (Folder::new("command"), Fake::new(true, true));
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        wait_for(&link, 30, |s| s.phase == Phase::Connected).await;
        let r = link.command(Command::StartWatering).await.unwrap();
        assert_eq!(r.code, Code::OK);
        assert_eq!(sim.done(), ["open", "time", "water"]);
        // One that fails with the connection says so, and the link connects again.
        sim.with(|s| s.broken = true);
        assert!(link.command(Command::StartWatering).await.is_err());
        wait_for(&link, 30, |s| s.phase == Phase::Searching).await;
        wait_for(&link, 30, |s| s.phase == Phase::Connected).await;
        link.stop().await;
    }

    #[tokio::test(start_paused = true)]
    async fn a_stranger_is_left_alone_until_asked_to_pair() {
        let (dir, sim) = (Folder::new("pair"), Fake::new(true, false));
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        wait_for(&link, 30, |s| s.phase == Phase::NotPaired).await;
        sleep(Duration::from_secs(600)).await;
        assert!(sim.done().is_empty());
        link.pair(false).await.unwrap();
        wait_for(&link, 10, |s| s.phase == Phase::Connected).await;
        sleep(Duration::from_secs(2)).await; // the clock is set on a whole second
        assert_eq!(sim.done(), ["pair", "open", "time"]);
        // Asked once more, nothing happens to the working pairing.
        link.pair(true).await.unwrap();
        assert_eq!(sim.done().len(), 3);
        link.stop().await;
    }

    #[tokio::test(start_paused = true)]
    async fn a_dropped_bond_shows_and_pairing_again_helps() {
        let (dir, sim) = (Folder::new("bond"), Fake::new(true, true));
        sim.with(|s| s.bond_dropped = true);
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        let s = wait_for(&link, 60, |s| s.refused).await;
        assert!(s.problem.is_some());
        link.pair(true).await.unwrap();
        let s = wait_for(&link, 10, |s| s.phase == Phase::Connected).await;
        assert!(!s.refused);
        sleep(Duration::from_secs(2)).await; // the clock is set on a whole second
        assert_eq!(sim.done(), ["unpair", "pair", "open", "time"]);
        link.stop().await;
    }

    #[tokio::test(start_paused = true)]
    async fn pairing_with_nothing_there_says_so() {
        let (dir, sim) = (Folder::new("nothing"), Fake::new(false, false));
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        assert!(matches!(link.pair(false).await, Err(Error::NotFound)));
        assert_eq!(link.state().borrow().phase, Phase::Searching);
        // Retry looks at once instead of after the pause.
        sleep(Duration::from_secs(300)).await;
        sim.with(|s| (s.there, s.paired) = (true, true));
        link.retry().await;
        wait_for(&link, 5, |s| s.phase == Phase::Connected).await;
        link.stop().await;
    }

    #[tokio::test(start_paused = true)]
    async fn stopping_while_connecting_leaves_nothing_open() {
        let (dir, sim) = (Folder::new("stop"), Fake::new(true, true));
        let link = Link::start(sim.clone(), &dir.log()).unwrap();
        wait_for(&link, 30, |s| s.phase == Phase::Connecting).await;
        link.stop().await;
        assert_eq!(sim.done(), ["open"]);
        assert_eq!(sim.with(|s| s.open), 0);
    }
}
