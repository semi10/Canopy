//! A connection to the C6: subscribed to what it reports, and able to send commands.

use std::pin::Pin;
use std::time::Duration;

use btleplug::api::{Characteristic, Peripheral as _, ValueNotification, WriteType};
use btleplug::platform::Peripheral;
use canopy_proto::{
    COMMAND_UUID, Command, CommandResult, SETTINGS_UUID, STATUS_UUID, Settings, Status,
};
use futures::{Stream, StreamExt};
use tokio::time::{Instant, timeout_at};

use crate::{CONNECT_TIMEOUT, Error, Result};

/// Reformatting the log erases 256 KB of flash, which takes the longest.
const RESULT_TIMEOUT: Duration = Duration::from_secs(20);

/// Something the C6 sent.
#[derive(Debug, Clone)]
pub enum Event {
    Status(Status),
    Settings(Settings),
    Result(CommandResult),
}

pub struct Session {
    peripheral: Peripheral,
    command: Characteristic,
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
        let chars = p.characteristics();
        let find = |uuid| {
            chars
                .iter()
                .find(|c| c.uuid == uuid)
                .cloned()
                .ok_or(Error::NoService)
        };
        let command = find(COMMAND_UUID)?;
        let (status_char, settings_char) = (find(STATUS_UUID)?, find(SETTINGS_UUID)?);
        // Before subscribing, so nothing is missed.
        let incoming = p.notifications().await?;
        for c in [&command, &settings_char, &status_char] {
            p.subscribe(c).await?;
        }
        // The C6 sends both now, but only to a new subscriber. If another program on this
        // computer already is one, the system shares its connection: so read them.
        let status = Status::decode(&p.read(&status_char).await?)?;
        let settings = Settings::decode(&p.read(&settings_char).await?)?;
        Ok(Self {
            peripheral: p.clone(),
            command,
            incoming,
            number: first_number(),
            status,
            settings,
        })
    }

    /// The next thing the C6 sends, or `None` at the deadline.
    pub async fn next(&mut self, until: Instant) -> Result<Option<Event>> {
        loop {
            let Ok(n) = timeout_at(until, self.incoming.next()).await else {
                return Ok(None);
            };
            let Some(event) = decode(n.ok_or(Error::Closed)?) else {
                continue;
            };
            let event = event?;
            match &event {
                Event::Status(s) => self.status = s.clone(),
                Event::Settings(s) => self.settings = *s,
                Event::Result(_) => {}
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

    pub async fn close(self) {
        let _ = self.peripheral.disconnect().await;
    }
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
        _ => return None,
    };
    Some(event.map_err(Error::from))
}
