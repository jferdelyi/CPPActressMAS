/**************************************************************************
 *                                                                        *
 *  Description: CPPActressMas multi-agent framework                      *
 *  Website:     https://github.com/jferdelyi/CPPActressMAS               *
 *  Copyright:   (c) 2023-Today, Jean-François Erdelyi                    *
 *                                                                        *
 *  CPP version of ActressMAS by Florin Leon                              *
 *  https://github.com/florinleon/ActressMas                              *
 *                                                                        *
 *  This program and the accompanying materials are made available under  *
 *  the terms of the Eclipse Public License 2.0, which is available at    *
 *  https://www.eclipse.org/legal/epl-2.0/ and in the LICENSE file.       *
 *                                                                        *
 *  SPDX-License-Identifier: EPL-2.0                                      *
 *                                                                        *
 **************************************************************************/

//! The machine bus: the processes of one machine that share a namespace, linked by Unix domain sockets, under Windows
//! too (src/CPPActressMAS/transport/loopback/MachineBus.cpp). Each process listens on its socket in a rendezvous folder, one per
//! user and namespace, and connects to the sockets already there: direct links, no relay, no daemon. Every frame goes
//! to every linked process; each one keeps what is addressed to it.
//!
//! A frame: its length (4 bytes, little endian), the kind of its address (1 byte), the length of its target (2 bytes,
//! little endian), the target, the payload (an encoded envelope). The first frame of a link is a hello: the node id of
//! its sender as target, no payload. Right after its hello, a process sends the presences it keeps.

#[cfg(unix)]
use crate::error::ErrorKind;
use crate::error::{Error, Result};
// Defined with the link they make up; their paths here stay
pub use crate::link::{AddressKind, BusEvent, Frame};
use crate::link::{tell, wait_for_end};
use std::io::{Read, Write};
#[cfg(unix)]
use std::os::unix::fs::{MetadataExt, PermissionsExt};
#[cfg(unix)]
use std::os::unix::net::{UnixListener, UnixStream};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{Arc, Condvar, Mutex, MutexGuard, PoisonError};
use std::thread::JoinHandle;
use std::time::{Duration, SystemTime};
#[cfg(windows)]
use uds_windows::{UnixListener, UnixStream};

/// The kind of the first frame of a link.
pub const HELLO: u8 = 0xFF;

/// The characters of the node id in the name of a socket file.
pub const SOCKET_NAME_LENGTH: usize = 12;

/// A socket file that refuses connections is removed only once that old: a newcomer between bind and listen refuses
/// for an instant.
pub const STALE_AFTER: Duration = Duration::from_secs(2);

/// The acceptor sleeps that long between two looks at the listening socket; closing wakes it at once.
const ACCEPT_SLEEP: Duration = Duration::from_millis(20);

/// The default folder of a user, under macOS and Linux.
#[cfg(unix)]
fn default_base_of(uid: u32) -> PathBuf {
    short_temp_dir().join(format!("cam-{uid}"))
}

/// A frame as bytes.
pub fn encode_frame(kind: u8, target: &str, payload: &[u8]) -> Vec<u8> {
    let rest = 1 + 2 + target.len() + payload.len();
    let mut frame = Vec::with_capacity(4 + rest);
    frame.extend_from_slice(&(rest as u32).to_le_bytes());
    frame.push(kind);
    frame.extend_from_slice(&(target.len() as u16).to_le_bytes());
    frame.extend_from_slice(target.as_bytes());
    frame.extend_from_slice(payload);
    frame
}

/// The frames of a link, from the bytes as they come, in pieces of any size.
#[derive(Debug)]
pub struct FrameReader {
    buffer: Vec<u8>,
    max_bytes: usize,
}

impl FrameReader {
    /// A reader that accepts envelopes up to `max_bytes`.
    pub fn new(max_bytes: usize) -> Self {
        Self { buffer: Vec::new(), max_bytes }
    }

    /// Add the bytes read and give the complete frames; an error when the bytes are not frames of this bus.
    pub fn push(&mut self, bytes: &[u8]) -> Result<Vec<Frame>> {
        self.buffer.extend_from_slice(bytes);
        let mut frames = Vec::new();
        let mut offset = 0;
        while self.buffer.len() - offset >= 4 {
            let head = &self.buffer[offset..];
            let size = u32::from_le_bytes([head[0], head[1], head[2], head[3]]) as usize;
            if size < 3 || size > self.max_bytes + 1024 {
                return Err(Error::invalid("not a frame of the machine bus"));
            }
            if head.len() < 4 + size {
                break; // the rest comes next
            }
            let target_size = usize::from(u16::from_le_bytes([head[5], head[6]]));
            if 3 + target_size > size {
                return Err(Error::invalid("not a frame of the machine bus"));
            }
            frames.push(Frame { kind: head[4], target: String::from_utf8_lossy(&head[7..7 + target_size]).into_owned(), payload: head[7 + target_size..4 + size].to_vec() });
            offset += 4 + size;
        }
        self.buffer.drain(..offset);
        Ok(frames)
    }
}

/// The user id, read on a file this process creates: the rendezvous folder is the user's own.
#[cfg(unix)]
fn user_id() -> std::io::Result<u32> {
    let probe = std::env::temp_dir().join(format!(".cam-uid-{}-{:x}", std::process::id(), crate::identity::random_u64()));
    let file = std::fs::File::create(&probe)?;
    let uid = file.metadata().map(|metadata| metadata.uid());
    drop(file);
    remove_file(&probe);
    uid
}

/// A temporary folder where the path of a socket stays short: /tmp under Unix (the own temporary folder of macOS is too
/// deep for the 104 bytes of a socket path), the temporary folder of the user under Windows.
pub fn short_temp_dir() -> PathBuf {
    if cfg!(unix) { PathBuf::from("/tmp") } else { std::env::temp_dir() }
}

/// The rendezvous folder of a namespace: under `local_dir` when given, otherwise under CAM_LOCAL_DIR when set,
/// otherwise /tmp/cam-<user id>/<namespace> (macOS, Linux) or <temporary folder>/cam/<namespace> (Windows), as the C++.
pub fn rendezvous_folder(local_dir: Option<&Path>, namespace: &str) -> Result<PathBuf> {
    if let Some(folder) = local_dir {
        return Ok(folder.join(namespace));
    }
    if let Some(folder) = std::env::var_os("CAM_LOCAL_DIR").filter(|folder| !folder.is_empty()) {
        return Ok(PathBuf::from(folder).join(namespace));
    }
    Ok(default_rendezvous_base()?.join(namespace))
}

/// Where the rendezvous folders are when nothing is set: /tmp/cam-<user id> (macOS, Linux) or <temporary folder>/cam
/// (Windows, whose temporary folder of a user is already the user's alone).
fn default_rendezvous_base() -> Result<PathBuf> {
    #[cfg(unix)]
    {
        Ok(default_base_of(user_id().map_err(|error| Error::io("cannot read the user id", &error))?))
    }
    #[cfg(not(unix))]
    {
        Ok(short_temp_dir().join("cam"))
    }
}

/// A socket file of the rendezvous folder, as `cam doctor` sees it.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SocketReport {
    /// Its path.
    pub path: PathBuf,
    /// True when a process accepts connections on it.
    pub alive: bool,
    /// How long since it was written.
    pub age: Duration,
}

/// The socket files of a rendezvous folder, each one tried once; nothing when the folder does not exist.
pub fn inspect(folder: &Path) -> Vec<SocketReport> {
    let mut reports = Vec::new();
    let Ok(entries) = std::fs::read_dir(folder) else {
        return reports;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        if path.extension().is_none_or(|extension| extension != "sock") {
            continue;
        }
        let alive = UnixStream::connect(&path).is_ok();
        reports.push(SocketReport { age: age(&path), alive, path });
    }
    reports.sort_by(|left, right| left.path.cmp(&right.path));
    reports
}

fn age(path: &Path) -> Duration {
    std::fs::metadata(path).and_then(|metadata| metadata.modified()).ok().and_then(|written| SystemTime::now().duration_since(written).ok()).unwrap_or_default()
}

struct Link {
    /// Writes, one frame at a time.
    writer: Mutex<UnixStream>,
    /// Shuts the link down without waiting for a writer.
    control: UnixStream,
    /// True when this process opened it.
    outgoing: bool,
    /// The node id of the other end, known after its hello.
    node: Mutex<String>,
    alive: AtomicBool,
}

struct Shared {
    node_id: String,
    max_bytes: usize,
    open: AtomicBool,
    links: Mutex<Vec<Arc<Link>>>,
    readers: Mutex<Vec<JoinHandle<()>>>,
    events: Sender<BusEvent>,
    /// The frames a new link receives right after the hello (the presences this process keeps).
    snapshot: Mutex<Vec<(u8, String, Vec<u8>)>>,
    /// The sleep of the acceptor, which `close` ends.
    sleep: Mutex<()>,
    wake: Condvar,
}

/// A lock that survives a thread that panicked while holding it.
fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

/// This process on the machine bus of a namespace.
pub struct MachineBus {
    shared: Arc<Shared>,
    socket_path: PathBuf,
    folder: PathBuf,
    acceptor: Option<JoinHandle<()>>,
}

impl MachineBus {
    /// Listen in the rendezvous folder (`rendezvous_folder`), connect to the processes already there, start reading.
    /// `snapshot` is what each link receives after the hello; the events come on the receiver.
    pub fn open(folder: &Path, node_id: &str, max_bytes: usize, snapshot: Vec<(u8, String, Vec<u8>)>) -> Result<(Self, Receiver<BusEvent>)> {
        let folder = folder.to_path_buf();
        std::fs::create_dir_all(&folder).map_err(|error| Error::io(&format!("cannot create the rendezvous folder {}", folder.display()), &error))?;
        // The folder is the user's alone (under Windows, the temporary folder of the user already is)
        #[cfg(unix)]
        keep_to_the_user(&folder)?;
        let socket_path = folder.join(format!("{}.sock", &node_id[..node_id.len().min(SOCKET_NAME_LENGTH)]));
        remove_file(&socket_path);
        let listener = UnixListener::bind(&socket_path).map_err(|error| Error::io(&format!("cannot listen on {} (set CAM_LOCAL_DIR to a shorter folder if the path is too long)", socket_path.display()), &error))?;
        listener.set_nonblocking(true).map_err(|error| Error::io("cannot set the listening socket", &error))?;
        let (events, receiver) = channel();
        let shared = Arc::new(Shared {
            node_id: node_id.to_string(),
            max_bytes,
            open: AtomicBool::new(true),
            links: Mutex::new(Vec::new()),
            readers: Mutex::new(Vec::new()),
            events,
            snapshot: Mutex::new(snapshot),
            sleep: Mutex::new(()),
            wake: Condvar::new(),
        });
        // The processes already there: connect to each; a socket that refuses for a while is left by a dead process
        if let Ok(entries) = std::fs::read_dir(&folder) {
            for entry in entries.flatten() {
                let path = entry.path();
                if path == socket_path || path.extension().is_none_or(|extension| extension != "sock") {
                    continue;
                }
                match UnixStream::connect(&path) {
                    Ok(stream) => add_link(&shared, stream, true),
                    Err(_) if age(&path) > STALE_AFTER => {
                        remove_file(&path);
                    }
                    Err(_) => {}
                }
            }
        }
        let accept_shared = Arc::clone(&shared);
        let acceptor = std::thread::spawn(move || accept_loop(&accept_shared, &listener));
        Ok((Self { shared, socket_path, folder, acceptor: Some(acceptor) }, receiver))
    }

    /// The rendezvous folder of this bus.
    pub fn folder(&self) -> &Path {
        &self.folder
    }

    /// The socket of this process.
    pub fn socket_path(&self) -> &Path {
        &self.socket_path
    }

    /// Replace what a new link receives after the hello.
    pub fn set_snapshot(&self, snapshot: Vec<(u8, String, Vec<u8>)>) {
        *lock(&self.shared.snapshot) = snapshot;
    }

    /// Send a frame to every linked process.
    pub fn publish(&self, kind: AddressKind, target: &str, payload: &[u8]) {
        let frame = encode_frame(kind as u8, target, payload);
        let links: Vec<Arc<Link>> = lock(&self.shared.links).clone();
        for link in links {
            send_frame(&link, &frame);
        }
    }

    /// The node ids of the processes linked now, one per process (a link without its hello yet is left out).
    pub fn linked_nodes(&self) -> Vec<String> {
        let mut nodes = Vec::new();
        for link in lock(&self.shared.links).iter() {
            let node = lock(&link.node).clone();
            if link.alive.load(Ordering::Acquire) && !node.is_empty() && !nodes.contains(&node) {
                nodes.push(node);
            }
        }
        nodes
    }

    /// The number of links, with or without their hello.
    pub fn link_count(&self) -> usize {
        lock(&self.shared.links).len()
    }

    /// Stop reading, close the links and remove the socket of this process.
    pub fn close(&mut self) {
        if !self.shared.open.swap(false, Ordering::AcqRel) {
            return;
        }
        // The acceptor may sleep: woken, it sees the bus closed at once (it reads that under the lock of its sleep)
        drop(lock(&self.shared.sleep));
        self.shared.wake.notify_all();
        if let Some(acceptor) = self.acceptor.take() {
            wait_for_end(acceptor);
        }
        let links: Vec<Arc<Link>> = std::mem::take(&mut *lock(&self.shared.links));
        for link in &links {
            link.alive.store(false, Ordering::Release);
            shut_down(link);
        }
        let readers: Vec<JoinHandle<()>> = std::mem::take(&mut *lock(&self.shared.readers));
        for reader in readers {
            wait_for_end(reader);
        }
        remove_file(&self.socket_path);
    }
}

impl Drop for MachineBus {
    fn drop(&mut self) {
        self.close();
    }
}

/// Shuts a link down at both ends: its reader ends.
#[expect(clippy::let_underscore_must_use, reason = "the other end already closed it: it is down, as asked")]
fn shut_down(link: &Link) {
    let _ = link.control.shutdown(std::net::Shutdown::Both);
}

/// Removes a file of this process, or a socket left by a dead one.
#[expect(clippy::let_underscore_must_use, reason = "most often it is not there; a socket that stays makes the bind fail, which says why")]
fn remove_file(path: &Path) {
    let _ = std::fs::remove_file(path);
}

/// The rendezvous folder is the user's alone, and no one else can replace it: the machine acts in the administration
/// channel because only its user reaches this folder (MachineBus::open of the C++). The default parent is closed too; one
/// that was given is checked, not changed.
#[cfg(unix)]
fn keep_to_the_user(folder: &Path) -> Result<()> {
    let uid = user_id().map_err(|error| Error::io("cannot read the user id", &error))?;
    let parent = folder.parent().unwrap_or(folder);
    let parent_place = if parent == default_base_of(uid) { Place::DefaultParent } else { Place::GivenParent };
    if parent_place == Place::DefaultParent {
        close_to_the_others(parent);
    }
    close_to_the_others(folder);
    for (path, place) in [(parent, parent_place), (folder, Place::Namespace)] {
        if let Some(why) = unsafe_folder(path, place, uid) {
            return Err(Error::new(ErrorKind::InvalidConfiguration, format!("the rendezvous folder {} is refused: {why}", path.display())));
        }
    }
    Ok(())
}

/// Closes a folder to the other users of the machine; a link keeps the rights of what it names.
#[cfg(unix)]
#[expect(clippy::let_underscore_must_use, reason = "a folder that stays open is refused right after, which says why")]
fn close_to_the_others(folder: &Path) {
    if !folder.is_symlink() {
        let _ = std::fs::set_permissions(folder, std::fs::Permissions::from_mode(0o700));
    }
}

/// What a folder is to the bus: the one of the namespace, or the one that holds it, the default one or a folder that
/// was given, which may be a link.
#[cfg(unix)]
#[derive(Clone, Copy, PartialEq, Eq)]
enum Place {
    DefaultParent,
    GivenParent,
    Namespace,
}

/// Why other users could reach the rendezvous folder or put their own in its place, None when they cannot: the folder of
/// the namespace is the user's and closed to the others; its parent is the user's, or root's and sticky (/tmp), and no
/// one else writes in it (`MachineBus::why_unsafe` of the C++).
#[cfg(unix)]
fn unsafe_folder(folder: &Path, place: Place, uid: u32) -> Option<String> {
    let parent = place != Place::Namespace;
    // Only a parent that was given may be reached through a link: whoever made another one could point it elsewhere
    let found = if place == Place::GivenParent { std::fs::metadata(folder) } else { std::fs::symlink_metadata(folder) };
    let metadata = match found {
        Ok(metadata) => metadata,
        Err(error) => return Some(error.to_string()),
    };
    if !metadata.is_dir() {
        return Some(if metadata.is_symlink() { "a symbolic link" } else { "not a folder" }.into());
    }
    if metadata.uid() != uid && !(parent && metadata.uid() == 0) {
        return Some("owned by another user".into());
    }
    let mode = metadata.mode();
    if parent {
        // Group or others may write, without the sticky bit that keeps each one to their own files
        return (mode & 0o022 != 0 && mode & 0o1000 == 0).then(|| "other users may write in it".into());
    }
    (mode & 0o077 != 0).then(|| "open to other users".into())
}

fn send_frame(link: &Link, frame: &[u8]) {
    if !link.alive.load(Ordering::Acquire) {
        return;
    }
    // Rust ignores SIGPIPE: a write on a link whose other end is gone returns an error
    if lock(&link.writer).write_all(frame).is_err() {
        link.alive.store(false, Ordering::Release);
    }
}

fn add_link(shared: &Arc<Shared>, stream: UnixStream, outgoing: bool) {
    let (Ok(writer), Ok(control)) = (stream.try_clone(), stream.try_clone()) else {
        return;
    };
    let link = Arc::new(Link { writer: Mutex::new(writer), control, outgoing, node: Mutex::new(String::new()), alive: AtomicBool::new(true) });
    lock(&shared.links).push(Arc::clone(&link));
    send_frame(&link, &encode_frame(HELLO, &shared.node_id, &[]));
    let snapshot = lock(&shared.snapshot).clone();
    for (kind, target, payload) in snapshot {
        send_frame(&link, &encode_frame(kind, &target, &payload));
    }
    let reader_shared = Arc::clone(shared);
    let reader = std::thread::spawn(move || read_loop(&reader_shared, &link, stream));
    lock(&shared.readers).push(reader);
}

fn accept_loop(shared: &Arc<Shared>, listener: &UnixListener) {
    while shared.open.load(Ordering::Acquire) {
        match listener.accept() {
            Ok((stream, _)) => {
                if stream.set_nonblocking(false).is_ok() {
                    add_link(shared, stream, false);
                }
            }
            // Nothing to accept, or an error: sleep until the next look, or until close() wakes the acceptor
            Err(_) => {
                let asleep = lock(&shared.sleep);
                drop(shared.wake.wait_timeout_while(asleep, ACCEPT_SLEEP, |_| shared.open.load(Ordering::Acquire)).unwrap_or_else(PoisonError::into_inner));
            }
        }
    }
}

fn read_loop(shared: &Arc<Shared>, link: &Arc<Link>, mut stream: UnixStream) {
    let mut reader = FrameReader::new(shared.max_bytes);
    let mut chunk = vec![0_u8; 65536];
    loop {
        let read = match stream.read(&mut chunk) {
            Ok(0) | Err(_) => break,
            Ok(read) => read,
        };
        if !link.alive.load(Ordering::Acquire) {
            break;
        }
        let Ok(frames) = reader.push(&chunk[..read]) else {
            break; // not a frame of this bus
        };
        for frame in frames {
            if frame.kind == HELLO {
                on_hello(shared, link, &frame.target);
            } else if AddressKind::from_byte(frame.kind).is_some() {
                tell(&shared.events, BusEvent::Frame(frame));
            }
        }
    }
    lose_link(shared, link);
}

fn on_hello(shared: &Shared, link: &Arc<Link>, node: &str) {
    let mut extra = None;
    {
        let links = lock(&shared.links);
        *lock(&link.node) = node.to_string();
        for other in links.iter() {
            if !Arc::ptr_eq(other, link) && other.alive.load(Ordering::Acquire) && *lock(&other.node) == node {
                // Both processes connected to each other at once: keep the link opened by the smaller node id
                let keep_outgoing = shared.node_id.as_str() < node;
                extra = Some(if link.outgoing == keep_outgoing { Arc::clone(other) } else { Arc::clone(link) });
                break;
            }
        }
        if let Some(extra) = &extra {
            lock(&extra.node).clear(); // its end is not the end of the process
        }
    }
    if let Some(extra) = extra {
        extra.alive.store(false, Ordering::Release);
        shut_down(&extra);
    }
}

fn lose_link(shared: &Shared, link: &Arc<Link>) {
    link.alive.store(false, Ordering::Release);
    let node = lock(&link.node).clone();
    let mut last = !node.is_empty();
    {
        let mut links = lock(&shared.links);
        links.retain(|other| !Arc::ptr_eq(other, link));
        if links.iter().any(|other| other.alive.load(Ordering::Acquire) && *lock(&other.node) == node) {
            last = false;
        }
    }
    shut_down(link);
    if last && shared.open.load(Ordering::Acquire) {
        tell(&shared.events, BusEvent::NodeLost(node));
    }
}

impl crate::link::Link for MachineBus {
    fn publish(&self, kind: AddressKind, target: &str, payload: &[u8]) {
        MachineBus::publish(self, kind, target, payload);
    }

    fn linked_nodes(&self) -> Vec<String> {
        MachineBus::linked_nodes(self)
    }

    fn pending(&self) -> usize {
        // The links without their hello yet
        self.link_count().saturating_sub(MachineBus::linked_nodes(self).len())
    }

    fn close(&mut self) {
        MachineBus::close(self);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::temporary_folder::TemporaryFolder;

    fn sample() -> Vec<u8> {
        let mut bytes = encode_frame(HELLO, "node-a", &[]);
        bytes.extend(encode_frame(AddressKind::EnvPresence as u8, "env-1", &[0xCA, 2, 1, 0, 8, 1]));
        bytes.extend(encode_frame(AddressKind::EnvIn as u8, "env-2", b"payload"));
        bytes
    }

    #[test]
    fn the_rendezvous_folders_are_where_the_cpp_puts_them() {
        // MachineBus::rendezvous_folder of the C++: /tmp/cam-<user id>, or the temporary folder of the user under Windows
        let base = default_rendezvous_base().unwrap();
        #[cfg(unix)]
        {
            let name = base.file_name().unwrap().to_string_lossy().into_owned();
            assert_eq!(base.parent(), Some(Path::new("/tmp")));
            assert!(name.strip_prefix("cam-").is_some_and(|uid| uid.parse::<u32>().is_ok()), "{name}");
        }
        #[cfg(windows)]
        assert_eq!(base, std::env::temp_dir().join("cam"));
    }

    #[test]
    fn a_frame_has_its_length_its_kind_its_target_then_its_payload() {
        assert_eq!(encode_frame(3, "ab", &[9]), vec![6, 0, 0, 0, 3, 2, 0, b'a', b'b', 9]);
    }

    #[test]
    fn frames_cut_at_every_position_come_out_whole_and_in_order() {
        let bytes = sample();
        let whole = FrameReader::new(1 << 20).push(&bytes).unwrap();
        assert_eq!(whole.len(), 3);
        for cut in 0..=bytes.len() {
            let mut reader = FrameReader::new(1 << 20);
            let mut frames = reader.push(&bytes[..cut]).unwrap();
            frames.extend(reader.push(&bytes[cut..]).unwrap());
            assert_eq!(frames, whole, "cut at {cut}");
        }
    }

    #[test]
    fn bytes_that_are_not_frames_end_the_link() {
        assert!(FrameReader::new(1 << 20).push(&[2, 0, 0, 0, 1, 0]).is_err());
        assert!(FrameReader::new(16).push(&(4096_u32).to_le_bytes()).is_err());
        assert!(FrameReader::new(1 << 20).push(&[3, 0, 0, 0, 1, 9, 0]).is_err());
        // A target one byte longer than the frame holds
        assert!(FrameReader::new(1 << 20).push(&[4, 0, 0, 0, 1, 2, 0, b'a']).is_err());
    }

    /// A rendezvous folder of the test alone, short enough for a socket path.
    fn private_folder(name: &str) -> TemporaryFolder {
        TemporaryFolder::new(crate::machine_bus::short_temp_dir().join(format!("cam-bus-{}-{name}", std::process::id())))
    }

    fn wait_for(condition: impl Fn() -> bool) -> bool {
        let deadline = std::time::Instant::now() + Duration::from_secs(5);
        while !condition() {
            if std::time::Instant::now() > deadline {
                return false;
            }
            std::thread::sleep(Duration::from_millis(10));
        }
        true
    }

    #[test]
    fn two_processes_of_one_folder_link_name_each_other_and_see_the_end_of_the_other() {
        let folder = private_folder("pair");
        let snapshot = vec![(AddressKind::EnvPresence as u8, "env-a".to_string(), vec![1, 2, 3])];
        let (first, first_events) = MachineBus::open(&folder, "aaaaaaaa-0000-4000-8000-000000000001", 1 << 20, snapshot).unwrap();
        let (mut second, second_events) = MachineBus::open(&folder, "bbbbbbbb-0000-4000-8000-000000000002", 1 << 20, Vec::new()).unwrap();
        // Each one learns the node id of the other from its hello
        assert!(wait_for(|| second.linked_nodes() == ["aaaaaaaa-0000-4000-8000-000000000001"]));
        assert!(wait_for(|| first.linked_nodes() == ["bbbbbbbb-0000-4000-8000-000000000002"]));
        // The newcomer receives the snapshot right after the hello
        let frame = second_events.recv_timeout(Duration::from_secs(5)).unwrap();
        assert_eq!(frame, BusEvent::Frame(Frame { kind: AddressKind::EnvPresence as u8, target: "env-a".into(), payload: vec![1, 2, 3] }));
        // A publication reaches the other process
        second.publish(AddressKind::EnvIn, "env-a", b"hello");
        let frame = first_events.recv_timeout(Duration::from_secs(5)).unwrap();
        assert_eq!(frame, BusEvent::Frame(Frame { kind: AddressKind::EnvIn as u8, target: "env-a".into(), payload: b"hello".to_vec() }));
        // The end of a process is the end of its node, and its socket file goes
        let second_socket = second.socket_path().to_path_buf();
        second.close();
        assert!(!second_socket.exists());
        assert_eq!(first_events.recv_timeout(Duration::from_secs(5)).unwrap(), BusEvent::NodeLost("bbbbbbbb-0000-4000-8000-000000000002".into()));
        drop(first);
    }

    #[cfg(unix)]
    #[test]
    fn a_folder_that_other_users_could_change_is_refused_and_an_open_folder_of_the_user_is_closed() {
        // As the C++ (integration.machine): the same folders refused, in the same words
        let mode = |path: &Path| std::fs::metadata(path).unwrap().permissions().mode() & 0o7777;
        let open_to = |path: &Path, mode: u32| std::fs::set_permissions(path, std::fs::Permissions::from_mode(mode)).unwrap();
        let join = |folder: &Path| MachineBus::open(folder, "eeeeeeee-0000-4000-8000-000000000005", 1 << 20, Vec::new()).map(|(mut bus, _)| bus.close());
        let parent = private_folder("open");
        let folder = parent.join("cam-test-open");
        std::fs::create_dir_all(&folder).unwrap();
        // A parent where anyone writes: another user could put a folder of their own in place of the namespace
        open_to(&parent, 0o777);
        let error = join(&folder).unwrap_err();
        assert_eq!(error, Error::new(ErrorKind::InvalidConfiguration, format!("the rendezvous folder {} is refused: other users may write in it", parent.display())));
        assert_eq!(mode(&parent), 0o777); // given: checked, not changed
        // Sticky as /tmp: each one keeps their own folders
        open_to(&parent, 0o1777);
        join(&folder).unwrap();
        // The parent closed to the writes of the others; the folder of the namespace, found open, is closed
        open_to(&parent, 0o755);
        open_to(&folder, 0o777);
        join(&folder).unwrap();
        assert_eq!(mode(&folder), 0o700);
        // The folder of the namespace as a link: another folder would be taken for it, which keeps its rights
        let elsewhere = parent.join("elsewhere");
        std::fs::create_dir(&elsewhere).unwrap();
        open_to(&elsewhere, 0o755);
        let link = parent.join("cam-test-link");
        std::os::unix::fs::symlink(&elsewhere, &link).unwrap();
        assert_eq!(join(&link).unwrap_err().message, format!("the rendezvous folder {} is refused: a symbolic link", link.display()));
        assert_eq!(mode(&elsewhere), 0o755);
    }

    #[cfg(unix)]
    #[test]
    fn a_folder_of_another_user_is_refused_unless_it_is_the_parent_and_of_root() {
        let folder = private_folder("owner");
        std::fs::create_dir_all(&folder).unwrap();
        std::fs::set_permissions(&folder, std::fs::Permissions::from_mode(0o700)).unwrap();
        let uid = user_id().unwrap();
        for place in [Place::DefaultParent, Place::GivenParent, Place::Namespace] {
            assert_eq!(unsafe_folder(&folder, place, uid), None);
            assert_eq!(unsafe_folder(&folder, place, uid + 1).as_deref(), Some("owned by another user"));
        }
        assert_eq!(unsafe_folder(Path::new("/tmp"), Place::GivenParent, uid), None);
        // A link to a folder of the user: followed when the user gave it, refused as the default parent
        let link = folder.with_extension("link");
        remove_file(&link);
        std::os::unix::fs::symlink(&folder, &link).unwrap();
        assert_eq!(unsafe_folder(&link, Place::GivenParent, uid), None);
        for place in [Place::DefaultParent, Place::Namespace] {
            assert_eq!(unsafe_folder(&link, place, uid).as_deref(), Some("a symbolic link"));
        }
        remove_file(&link);
        let file = folder.join("file");
        std::fs::write(&file, "").unwrap();
        assert_eq!(unsafe_folder(&file, Place::Namespace, uid).as_deref(), Some("not a folder"));
        assert!(unsafe_folder(&folder.join("absent"), Place::Namespace, uid).is_some());
    }

    #[test]
    fn a_socket_left_by_a_dead_process_is_reported_then_removed_once_two_seconds_old() {
        let folder = private_folder("stale");
        std::fs::create_dir_all(&folder).unwrap();
        let stale = folder.join("deadbeef-000.sock");
        drop(UnixListener::bind(&stale).unwrap());
        let reports = inspect(&folder);
        assert_eq!(reports.len(), 1);
        assert!(!reports[0].alive);
        // Younger than two seconds: kept (a newcomer between bind and listen refuses for an instant)
        let (mut bus, _) = MachineBus::open(&folder, "cccccccc-0000-4000-8000-000000000003", 1 << 20, Vec::new()).unwrap();
        assert!(stale.exists());
        bus.close();
        std::thread::sleep(STALE_AFTER + Duration::from_millis(200));
        let (mut bus, _) = MachineBus::open(&folder, "cccccccc-0000-4000-8000-000000000003", 1 << 20, Vec::new()).unwrap();
        assert!(!stale.exists());
        bus.close();
    }

    #[test]
    fn closing_a_bus_does_not_wait_for_the_sleep_of_its_acceptor() {
        // The acceptor sleeps between two looks at the listening socket (20 ms); closing wakes it, so a close takes far
        // less than that sleep
        let folder = private_folder("close");
        let mut closes = Vec::new();
        for _ in 0..9 {
            let (mut bus, _) = MachineBus::open(&folder, "dddddddd-0000-4000-8000-000000000004", 1 << 20, Vec::new()).unwrap();
            std::thread::sleep(Duration::from_millis(2)); // the acceptor is asleep
            let start = std::time::Instant::now();
            bus.close();
            closes.push(start.elapsed());
        }
        closes.sort();
        let median = closes[closes.len() / 2];
        assert!(median < Duration::from_millis(10), "median close {median:?}");
    }

    #[test]
    fn the_keys_follow_the_fixed_level_scheme() {
        assert_eq!(AddressKind::EnvIn.key("demo", "e1"), "cam/v1/demo/env/e1/in");
        assert_eq!(AddressKind::AllIn.key("demo", ""), "cam/v1/demo/all/in");
    }

    #[test]
    fn a_key_of_the_namespace_reads_back_as_its_kind_and_its_target() {
        for kind in (0..=5).filter_map(AddressKind::from_byte) {
            let target = if kind == AddressKind::AllIn { "" } else { "env-1" };
            assert_eq!(AddressKind::parse_key(&kind.key("demo", target), "demo"), Some((kind, target.to_string())), "{kind:?}");
        }
        assert_eq!(AddressKind::parse_key("cam/v1/other/env/env-1/in", "demo"), None);
        assert_eq!(AddressKind::parse_key("cam/v1/demo/env/env-1/state", "demo"), None);
        assert_eq!(AddressKind::parse_key("cam/v1/demo/env/env 1/in", "demo"), None);
    }
}
