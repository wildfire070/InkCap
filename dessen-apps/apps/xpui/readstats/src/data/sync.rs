//! Importing the reading history kept on CrossPoint Sync, in three steps the
//! screen runs one at a time, so the reader sees what is happening between
//! them: ask the password, ask the server where the history is, download it.

use alloc::vec;
use alloc::vec::Vec;
use dessen::http::Request;

use crate::data::log::LOG;
use crate::support::bytes::Bytes;
use crate::support::json;

/// The firmware's sync settings (crosspoint-reader
/// `lib/KOReaderSync/KOReaderCredentialStore`): the server and username are
/// plain JSON there; the password is not, so the reader types it.
const SETTINGS: &[u8] = b"/.crosspoint/koreader.json";
const DEFAULT_SERVER: &[u8] = b"https://sync.crosspointreader.com";
/// Where the server says the history is.
const EXPORT_LINK: &[u8] = b"/api/v1/stats/sessions/export-link?tz=";
/// The server's answer to the export-link request, and the request itself.
const ANSWER_BYTES: usize = 1536;

/// What went wrong, as the reader is told it; empty when the reader
/// cancelled the password prompt, which needs no word.
pub type Failure = &'static str;

/// The CrossPoint Sync account set up on this reader. Its parts are on the
/// heap, so the screen that keeps it stays small to move.
pub struct Account {
    /// The server's base URL, without a trailing slash.
    server: Vec<u8>,
    user: Vec<u8>,
}

/// The password the reader typed, kept only until the server has answered.
pub type Password = Vec<u8>;

/// Where the history can be downloaded from, as the server answered.
pub struct ExportLink {
    url: Vec<u8>,
    /// Whether some of the time is estimated from pages turned.
    pub estimated: bool,
}

impl Account {
    /// The account in the firmware's settings; `None` without one.
    #[inline(never)] // its buffers stay off the caller's frame
    pub fn load() -> Option<Account> {
        let mut settings = [0u8; 2048];
        let len = dessen::dsn_fs_read(SETTINGS, &mut settings);
        if len <= 0 {
            return None;
        }
        let settings = &settings[..(len as usize).min(settings.len())];
        let mut user = [0u8; 64];
        let user_len =
            json::string(settings, b"\"username\":", &mut user).filter(|len| *len > 0)?;
        let mut url = [0u8; 200];
        let url_len = json::string(settings, b"\"serverUrl\":", &mut url).unwrap_or(0);
        let url = &url[..url_len];
        // KOReaderCredentialStore::getBaseUrl: the default server, http://
        // when there is no scheme, no trailing slash.
        let mut server = Bytes::<256>::new();
        let fits = match url {
            [] => server.push(DEFAULT_SERVER),
            url if url.windows(3).any(|window| window == b"://") => server.push(url),
            url => server.push_all(&[b"http://", url]),
        };
        server.trim_end(b'/');
        fits.then(|| Account {
            server: server.as_slice().to_vec(),
            user: user[..user_len].to_vec(),
        })
    }

    /// Step 1: asks the reader for the account's password, with the
    /// firmware's keyboard.
    #[inline(never)]
    pub fn ask_password(&self) -> Result<Password, Failure> {
        let mut prompt = Bytes::<100>::new();
        prompt.push_all(&[b"CrossPoint Sync password for ", &self.user]);
        let mut typed = [0u8; 128];
        let len = dessen::dsn_text_input(prompt.as_slice(), &mut typed);
        if len <= 0 {
            return Err("");
        }
        let typed = &typed[..(len as usize).min(typed.len())];
        if typed.iter().any(|byte| *byte < 32 || *byte == 127) {
            return Err("That password can't be sent from here.");
        }
        Ok(typed.to_vec())
    }

    /// Step 2: joins Wi-Fi and asks the server (crosspoint-sync
    /// `GET /api/v1/stats/sessions/export-link`) where the history is,
    /// dated in the zone `offset_minutes` behind UTC.
    #[inline(never)]
    pub fn export_link(
        &self,
        password: &Password,
        offset_minutes: i32,
    ) -> Result<ExportLink, Failure> {
        if dessen::dsn_wifi_connect() < 0 {
            return Err("Couldn't connect to Wi-Fi.");
        }
        let zone = xpui::join!(offset_minutes);
        let mut url = Bytes::<384>::new();
        if !url.push_all(&[&self.server, EXPORT_LINK, zone.as_bytes()]) {
            return Err("These sync settings are too long to use here.");
        }
        // The server takes the typed password as the key, like other kosync
        // clients that send it.
        let mut buffer = vec![0u8; ANSWER_BYTES];
        let answer = Request::get(url.as_slice())
            .header("x-auth-user", &self.user)
            .header("x-auth-key", password)
            .send(&mut buffer)
            .map_err(|_| "Couldn't reach CrossPoint Sync.")?;
        if answer.status == 401 {
            return Err("Wrong password.");
        }
        let body = answer.body;
        let mut path = [0u8; 512];
        let path = match json::string(body, b"\"path\":", &mut path) {
            Some(len) if answer.status == 200 && len > 0 => &path[..len],
            _ => return Err("This sync server can't send reading history yet."),
        };
        if json::after(body, b"\"sessions\":").is_some()
            && json::number(body, b"\"sessions\":") == 0
        {
            return Err("There's no reading history on CrossPoint Sync to import yet.");
        }
        Ok(ExportLink {
            url: [self.server.as_slice(), path].concat(),
            estimated: json::after(body, b"\"estimated\":true").is_some(),
        })
    }
}

impl ExportLink {
    /// What the reader sees while the history downloads.
    pub fn progress(&self) -> &'static str {
        if self.estimated {
            "Downloading your reading history. Time for days synced without it is estimated from pages."
        } else {
            "Downloading your reading history..."
        }
    }

    /// Step 3: downloads the history into the log, which is missing or
    /// empty here, so writing it whole loses nothing. Back and Home stop it.
    #[inline(never)]
    pub fn download(&self) -> Result<(), Failure> {
        match Request::get(&self.url).save_to(LOG) {
            Ok(_) => Ok(()),
            Err(_) => Err("The download didn't finish. Try again."),
        }
    }
}
