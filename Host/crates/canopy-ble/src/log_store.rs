//! This computer's copy of the C6's log (System ADR-013): a file of raw 16-byte records,
//! to which each fetch adds the new ones. A log that starts again on the C6 gets a new
//! file, and the old one is kept beside it (System ADR-012).

use std::fs::{File, OpenOptions};
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};

use canopy_proto::log::{RECORD_LEN, RawRecord, Record};

use crate::{Error, Result, Session};

pub struct LogStore {
    path: PathBuf,
    file: File,
    last: Option<RawRecord>,
}

/// What a fetch did.
#[derive(Debug, Default, PartialEq, Eq)]
pub struct Fetched {
    pub new: u32,
    /// Where the previous log was put, when the C6's log had started again.
    pub old_log: Option<PathBuf>,
}

/// Whether the C6 still has the log this copy belongs to. `first` is what it sent when
/// asked for one record from the copy's last one on, `newest` its newest number.
fn same_log(last: &RawRecord, first: Option<&RawRecord>, newest: Option<u32>) -> bool {
    let seq = |r: &RawRecord| u32::from_le_bytes([r[0], r[1], r[2], r[3]]);
    match first {
        _ if newest.is_none_or(|n| n < seq(last)) => false,
        Some(r) if seq(r) == seq(last) => r == last,
        // It is no longer held, or no longer reads: the log goes on with a gap.
        _ => true,
    }
}

/// All records of a copy, oldest first, also while a [`LogStore`] adds to it. A damaged one
/// is left out.
pub fn read(path: &Path) -> Result<Vec<Record>> {
    Ok(decode(&std::fs::read(path)?))
}

/// The first free `<name>.<n>.<extension>` beside a copy.
fn free_name(path: &Path) -> Result<PathBuf> {
    let stem = path.file_stem().unwrap_or_default().to_string_lossy();
    let ext = path.extension().unwrap_or_default().to_string_lossy();
    (1..)
        .map(|n: u32| path.with_file_name(format!("{stem}.{n}.{ext}")))
        .find(|p| !p.exists())
        .ok_or_else(|| Error::LogFile(path.to_owned()))
}

/// Move a file that [`LogStore::open`] refuses out of the way, so that a new copy can start:
/// the C6 still has the records. Returns where it is now.
pub fn put_aside(path: &Path) -> Result<PathBuf> {
    let to = free_name(path)?;
    std::fs::rename(path, &to)?;
    Ok(to)
}

fn decode(bytes: &[u8]) -> Vec<Record> {
    let (records, _) = bytes.as_chunks::<RECORD_LEN>();
    records.iter().filter_map(Record::decode).collect()
}

impl LogStore {
    /// Open the copy, or start an empty one. What this computer left unfinished at the end
    /// when it lost power (a record cut short, or space never filled in) is removed, and
    /// fetched again. A file that doesn't start with a record is not a log: left alone.
    pub fn open(path: &Path) -> Result<Self> {
        let mut file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .open(path)?;
        let len = file.metadata()?.len();
        let mut read = |at: u64| -> Result<Option<RawRecord>> {
            let mut r = [0; RECORD_LEN];
            file.seek(SeekFrom::Start(at))?;
            file.read_exact(&mut r)?;
            Ok(Record::decode(&r).map(|_| r))
        };
        let mut whole = len - len % RECORD_LEN as u64;
        if whole > 0 && read(0)?.is_none() {
            return Err(Error::LogFile(path.to_owned()));
        }
        let mut last = None;
        while whole > 0 {
            last = read(whole - RECORD_LEN as u64)?;
            if last.is_some() {
                break;
            }
            whole -= RECORD_LEN as u64;
        }
        if whole != len {
            file.set_len(whole)?;
        }
        file.seek(SeekFrom::End(0))?;
        Ok(Self {
            path: path.to_owned(),
            file,
            last,
        })
    }

    /// The newest record's number; 0 = none.
    pub fn last_seq(&self) -> u32 {
        self.last
            .as_ref()
            .and_then(Record::decode)
            .map_or(0, |r| r.seq)
    }

    /// Fetch what is new on the C6, at most `max` records (0 = all), and add it. What arrived stays, even if the rest fails:
    /// the next fetch goes on from there.
    pub async fn update(&mut self, session: &mut Session, max: u32) -> Result<Fetched> {
        let mut done = Fetched::default();
        if let Some(last) = self.last {
            let mut first = None;
            let end = session
                .fetch_log(self.last_seq(), 1, |r| {
                    first = r.first().copied();
                    Ok(())
                })
                .await?;
            if !same_log(&last, first.as_ref(), end) {
                done.old_log = Some(self.set_aside()?);
            }
        }
        let from = self.last_seq() + 1;
        session
            .fetch_log(from, max, |records| {
                done.new += records.len() as u32;
                self.append(records)
            })
            .await?;
        self.file.sync_all()?;
        Ok(done)
    }

    pub(crate) fn append(&mut self, records: &[RawRecord]) -> Result<()> {
        if let Some(last) = records.last() {
            let end = self.file.metadata()?.len();
            if let Err(e) = self.file.write_all(records.as_flattened()) {
                // The disk is full, say. What was written in part would put every later
                // record out of step.
                self.file.set_len(end)?;
                self.file.seek(SeekFrom::End(0))?;
                return Err(e.into());
            }
            self.last = Some(*last);
        }
        Ok(())
    }

    /// Rename the file to the first free `<name>.<n>.<extension>` and start an empty one.
    fn set_aside(&mut self) -> Result<PathBuf> {
        let old = free_name(&self.path)?;
        // Windows renames an open file only if every handle allows it: copy, then empty it.
        std::fs::copy(&self.path, &old)?;
        self.file.set_len(0)?;
        self.file.seek(SeekFrom::Start(0))?;
        self.last = None;
        Ok(old)
    }

    /// The newest `n` records in the copy, oldest first. A damaged one is left out.
    pub fn newest(&mut self, n: usize) -> Result<Vec<Record>> {
        let len = self.file.seek(SeekFrom::End(0))?;
        let want = (n as u64).saturating_mul(RECORD_LEN as u64).min(len);
        self.file.seek(SeekFrom::Start(len - want))?;
        let mut b = Vec::new();
        self.file.read_to_end(&mut b)?;
        Ok(decode(&b))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const A: RawRecord = [
        7, 0, 0, 0, 0x62, 0x99, 0x32, 0x6b, 0xa6, 0x06, 47, 1, 1, 0x02, 0x81, 0x35,
    ];

    #[test]
    fn tells_a_new_log_from_the_old_one() {
        let mut other = A;
        other[4] ^= 1;
        let mut later = A;
        later[0] = 9;
        assert!(same_log(&A, Some(&A), Some(7)));
        assert!(!same_log(&A, Some(&other), Some(7))); // the number reads differently
        assert!(!same_log(&A, None, Some(6))); // the C6's newest is below ours
        assert!(!same_log(&A, None, None)); // its log is empty
        assert!(same_log(&A, Some(&later), Some(20))); // ours was overwritten: a gap
        assert!(same_log(&A, None, Some(7))); // ours no longer reads
    }

    #[test]
    fn keeps_records_and_sets_an_old_log_aside() {
        let dir = std::env::temp_dir().join(format!("canopy-log-test-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let path = dir.join("log.bin");
        let mut s = LogStore::open(&path).unwrap();
        assert_eq!(s.last_seq(), 0);
        s.append(&[A, A]).unwrap();
        s.file.write_all(&A[..5]).unwrap(); // cut short
        drop(s);

        let mut s = LogStore::open(&path).unwrap();
        assert_eq!(s.last_seq(), 7);
        assert_eq!(std::fs::metadata(&path).unwrap().len(), 32);
        assert_eq!(s.newest(1).unwrap().len(), 1);
        assert_eq!(s.newest(10).unwrap().len(), 2);
        s.append(&[A]).unwrap(); // still at the end after reading
        assert_eq!(s.newest(10).unwrap().len(), 3);
        assert_eq!(read(&path).unwrap().len(), 3);

        assert_eq!(s.set_aside().unwrap(), dir.join("log.1.bin"));
        assert_eq!((s.last_seq(), s.newest(10).unwrap().len()), (0, 0));
        s.append(&[A]).unwrap();
        assert_eq!(s.set_aside().unwrap(), dir.join("log.2.bin"));
        assert_eq!(std::fs::metadata(dir.join("log.1.bin")).unwrap().len(), 48);

        let mut unfilled = A.to_vec();
        unfilled.extend([0; 40]);
        std::fs::write(&path, &unfilled).unwrap(); // power lost before the data was written
        let s = LogStore::open(&path).unwrap();
        assert_eq!(s.last_seq(), 7);
        assert_eq!(std::fs::metadata(&path).unwrap().len(), 16);
        drop(s);

        std::fs::write(&path, &A[..9]).unwrap(); // the very first record cut short
        assert_eq!(LogStore::open(&path).unwrap().last_seq(), 0);

        std::fs::write(&path, [0u8; 32]).unwrap(); // not a log: leave it alone
        assert!(LogStore::open(&path).is_err());
        assert_eq!(put_aside(&path).unwrap(), dir.join("log.3.bin"));
        assert_eq!(std::fs::read(dir.join("log.3.bin")).unwrap(), [0u8; 32]);
        assert_eq!(LogStore::open(&path).unwrap().last_seq(), 0);
        std::fs::remove_dir_all(&dir).unwrap();
    }
}
