//! A connection to the C6: subscribed to what it reports, and able to send commands.

use std::pin::Pin;
use std::time::Duration;

use btleplug::api::{Characteristic, Peripheral as _, ValueNotification, WriteType};
use btleplug::platform::Peripheral;
use canopy_proto::command::Code;
use canopy_proto::log::{self, LogMessage, RawRecord, Record};
use canopy_proto::{
    COMMAND_UUID, Command, CommandResult, LOG_UUID, SETTINGS_UUID, STATUS_UUID, Settings, Status,
};
use futures::{Stream, StreamExt};
use tokio::time::{Instant, timeout_at};

use crate::{CONNECT_TIMEOUT, Error, Result};

/// Reformatting the log erases 256 KB of flash, which takes the longest.
const RESULT_TIMEOUT: Duration = Duration::from_secs(20);

/// The C6 sends log messages without a pause.
const LOG_TIMEOUT: Duration = Duration::from_secs(10);

/// How often a quiet connection is checked.
const ALIVE_CHECK: Duration = Duration::from_secs(5);

/// How long the system may take to notice that the C6's characteristics changed.
const LAYOUT_TIMEOUT: Duration = Duration::from_secs(8);
const LAYOUT_RETRY: Duration = Duration::from_secs(1);

/// Something the C6 sent.
#[derive(Debug, Clone)]
pub enum Event {
    Status(Status),
    Settings(Settings),
    Result(CommandResult),
    Log(LogMessage),
}

pub struct Session {
    peripheral: Peripheral,
    command: Characteristic,
    log: Characteristic,
    incoming: Pin<Box<dyn Stream<Item = ValueNotification> + Send>>,
    number: u8,
    /// The latest received.
    pub status: Status,
    pub settings: Settings,
}

impl Session {
    /// Connect and subscribe. Needs a bond (see [`crate::pairing`]). End it with
    /// [`Session::close`]: a connection left open takes one of the C6's two.
    pub async fn open(p: &Peripheral) -> Result<Self> {
        let r = tokio::time::timeout(CONNECT_TIMEOUT, Self::try_open(p))
            .await
            .unwrap_or(Err(Error::Timeout("connecting")));
        if r.is_err() {
            let _ = p.disconnect().await;
        }
        r
    }

    async fn try_open(p: &Peripheral) -> Result<Self> {
        crate::connect(p).await?;
        wait_for_layout(p).await?;
        let chars = p.characteristics();
        let find = |uuid| {
            chars
                .iter()
                .find(|c| c.uuid == uuid)
                .cloned()
                .ok_or(Error::NoService)
        };
        let (command, log) = (find(COMMAND_UUID)?, find(LOG_UUID)?);
        let (status_char, settings_char) = (find(STATUS_UUID)?, find(SETTINGS_UUID)?);
        // Before subscribing, so nothing is missed.
        let incoming = p.notifications().await?;
        for c in [&command, &log, &settings_char, &status_char] {
            p.subscribe(c).await?;
        }
        // The C6 sends both now, but only to a new subscriber. If another program on this
        // computer already is one, the system shares its connection: so read them.
        let status = Status::decode(&p.read(&status_char).await?)?;
        let settings = Settings::decode(&p.read(&settings_char).await?)?;
        Ok(Self {
            peripheral: p.clone(),
            command,
            log,
            incoming,
            number: first_number(),
            status,
            settings,
        })
    }

    /// The next thing the C6 sends, or `None` at the deadline. [`Error::Closed`] within some
    /// seconds of the connection's end: btleplug's stream just goes quiet then.
    pub async fn next(&mut self, until: Instant) -> Result<Option<Event>> {
        loop {
            let check = until.min(Instant::now() + ALIVE_CHECK);
            let Ok(n) = timeout_at(check, self.incoming.next()).await else {
                if !self.peripheral.is_connected().await? {
                    return Err(Error::Closed);
                }
                if check == until {
                    return Ok(None);
                }
                continue;
            };
            let Some(event) = decode(n.ok_or(Error::Closed)?) else {
                continue;
            };
            let event = event?;
            match &event {
                Event::Status(s) => self.status = s.clone(),
                Event::Settings(s) => self.settings = *s,
                Event::Result(_) | Event::Log(_) => {}
            }
            return Ok(Some(event));
        }
    }

    /// Send a command and wait for its result. A refusal is a result, not an error.
    pub async fn command(&mut self, command: Command) -> Result<CommandResult> {
        self.number = self.number.wrapping_add(1);
        let number = self.number;
        let until = Instant::now() + RESULT_TIMEOUT;
        let bytes = command.encode(number);
        timeout_at(
            until,
            self.peripheral
                .write(&self.command, &bytes, WriteType::WithResponse),
        )
        .await
        .map_err(|_| Error::Timeout("sending the command"))??;
        loop {
            match self.next(until).await? {
                Some(Event::Result(r)) if r.number == number && r.op == command.op() => {
                    return Ok(r);
                }
                Some(_) => {}
                None => return Err(Error::Timeout("the C6's answer")),
            }
        }
    }

    /// Fetch up to `count` records (0 = all) from sequence number `from` on, and hand them
    /// over as they come. Checks every record and that none got lost on the way. Returns
    /// the newest number the C6 holds.
    pub async fn fetch_log(
        &mut self,
        from: u32,
        count: u32,
        mut take: impl FnMut(&[RawRecord]) -> Result<()>,
    ) -> Result<Option<u32>> {
        self.number = self.number.wrapping_add(1);
        let mine = self.number;
        let request = log::fetch(mine, from, count);
        self.peripheral
            .write(&self.log, &request, WriteType::WithResponse)
            .await?;
        let mut got = 0;
        loop {
            match self.next(Instant::now() + LOG_TIMEOUT).await? {
                Some(Event::Log(LogMessage::Batch { number, records })) if number == mine => {
                    if records.iter().any(|r| Record::decode(r).is_none()) {
                        return Err(Error::Log("a damaged record arrived".into()));
                    }
                    got += records.len() as u32;
                    take(&records)?;
                }
                Some(Event::Log(LogMessage::End {
                    number,
                    code,
                    sent,
                    newest,
                })) if number == mine => {
                    if code != Code::OK {
                        return Err(Error::Log(code.text()));
                    }
                    if sent != got {
                        return Err(Error::Log(format!("{got} of {sent} records arrived")));
                    }
                    return Ok(newest);
                }
                Some(_) => {}
                None => return Err(Error::Timeout("the log")),
            }
        }
    }

    pub async fn close(self) {
        let _ = self.peripheral.disconnect().await;
    }
}

/// After a firmware update the system may still know the old characteristics. The C6 tells
/// it to look again once the link is encrypted, which takes a few seconds. The C6 tells
/// each computer only once, so stay connected and wait.
async fn wait_for_layout(p: &Peripheral) -> Result<()> {
    let all = [STATUS_UUID, SETTINGS_UUID, COMMAND_UUID, LOG_UUID];
    let give_up = Instant::now() + LAYOUT_TIMEOUT;
    loop {
        let chars = p.characteristics();
        if all.iter().all(|u| chars.iter().any(|c| c.uuid == *u)) {
            return Ok(());
        }
        if Instant::now() >= give_up {
            return Err(Error::NoService);
        }
        tokio::time::sleep(LAYOUT_RETRY).await;
        look_again(p).await;
    }
}

/// A failure only means the system is still busy with it: the caller tries again.
#[cfg(not(target_os = "windows"))]
async fn look_again(p: &Peripheral) {
    let _ = p.discover_services().await;
}

/// btleplug on Windows keeps what it found until it reconnects. Windows itself holds the
/// connection for some seconds, so this does not interrupt it.
#[cfg(target_os = "windows")]
async fn look_again(p: &Peripheral) {
    let _ = p.disconnect().await;
    let _ = crate::connect(p).await;
}

/// Another program on this computer may share the connection and see the same results, so
/// don't all start from the same number.
fn first_number() -> u8 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map_or(0, |t| (t.subsec_micros() / 7) as u8)
}

/// `None` for a characteristic this version doesn't know.
fn decode(n: ValueNotification) -> Option<Result<Event>> {
    let event = match n.uuid {
        STATUS_UUID => Status::decode(&n.value).map(Event::Status),
        SETTINGS_UUID => Settings::decode(&n.value).map(Event::Settings),
        COMMAND_UUID => CommandResult::decode(&n.value).map(Event::Result),
        LOG_UUID => LogMessage::decode(&n.value).map(Event::Log),
        _ => return None,
    };
    Some(event.map_err(Error::from))
}
