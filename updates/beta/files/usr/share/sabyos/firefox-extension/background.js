/* sabyOS Video Downloader - downloads YouTube and other videos with yt-dlp.
 *
 * Two ways to start a download:
 *   - Right-click a video, a link or the page: "Download video with sabyOS".
 *   - Click the toolbar button on a video page.
 * YouTube links (www.youtube.com/watch?v=..., youtu.be/..., /shorts/...,
 * /live/...) are changed to a clean watch address. The address goes to the
 * sabyOS native helper, which runs yt-dlp and saves the file in ~/Videos.
 */
"use strict";

const HOST = "org.sabyos.videodownloader";
const TITLE = "sabyOS Video Downloader";
const VIDEO_PATH = /^\/(?:shorts|live|embed|v)\/([^\/?#]+)/i;
const VIDEO_SITES = /(youtube\.com|youtu\.be|vimeo\.com|twitch\.tv|dailymotion\.com|facebook\.com|instagram\.com|tiktok\.com|twitter\.com|x\.com)/i;

function parseUrl(text) {
  try {
    return new URL(text);
  } catch (e) {
    return null;
  }
}

// True for every YouTube address (also home page, channel, search, ...).
function isYouTube(text) {
  const u = parseUrl(text || "");
  if (!u) return false;
  const host = u.hostname.toLowerCase().replace(/^www\./, "").replace(/^m\./, "");
  return host === "youtu.be" || host === "youtube.com"
    || host === "music.youtube.com" || host === "youtube-nocookie.com";
}

// Return a clean watch address for a YouTube video link or page, or "" when
// the address is not a YouTube video (home page, channel, search, ...).
function youtubeVideo(text) {
  const u = parseUrl(text || "");
  if (!u || !/^https?:$/i.test(u.protocol)) return "";
  const host = u.hostname.toLowerCase().replace(/^www\./, "").replace(/^m\./, "");
  let id = "";
  if (host === "youtu.be") {
    id = (u.pathname.split("/")[1] || "");
  } else if (host === "youtube.com" || host === "music.youtube.com" || host === "youtube-nocookie.com") {
    if (u.pathname === "/watch" || u.pathname === "/watch/") {
      id = u.searchParams.get("v") || "";
    } else {
      const m = u.pathname.match(VIDEO_PATH);
      if (m) id = m[1];
    }
  }
  if (!/^[A-Za-z0-9_-]{11}$/.test(id)) return "";
  return "https://www.youtube.com/watch?v=" + id;
}

function pickUrl(info, tab) {
  info = info || {};
  const pageUrl = info.pageUrl || (tab && tab.url) || "";
  const linkUrl = info.linkUrl || "";
  const srcUrl = info.srcUrl || "";

  // A link to a YouTube video wins, wherever it is shown.
  const fromLink = youtubeVideo(linkUrl);
  if (fromLink) return fromLink;
  // On a YouTube page use the video of the page: the player address is a
  // blob: address and cannot be downloaded.
  const fromPage = youtubeVideo(pageUrl);
  if (fromPage) return fromPage;
  const fromSrc = youtubeVideo(srcUrl);
  if (fromSrc) return fromSrc;
  // A YouTube page or link without a video ID (home page, channel, search)
  // has nothing to download.
  if (isYouTube(pageUrl)) return "";

  // Other video sites: a real http(s) media address or video-site link first.
  if (srcUrl && /^https?:/i.test(srcUrl) && VIDEO_SITES.test(srcUrl)) return srcUrl;
  if (linkUrl && /^https?:/i.test(linkUrl) && VIDEO_SITES.test(linkUrl) && !isYouTube(linkUrl)) return linkUrl;
  if (pageUrl && VIDEO_SITES.test(pageUrl)) return pageUrl;
  if (linkUrl && /^https?:/i.test(linkUrl)) return linkUrl;
  if (srcUrl && /^https?:/i.test(srcUrl) && !/googlevideo\.com/i.test(srcUrl)) return srcUrl;
  return "";
}

function notify(message) {
  try {
    browser.notifications.create({
      type: "basic",
      iconUrl: browser.runtime.getURL("icons/icon96.png"),
      title: TITLE,
      message: message
    });
  } catch (e) {
    // Notifications are a nice-to-have; the download still runs.
  }
}

function startDownload(url) {
  if (!url) {
    notify("No video found on this page. Open a video or a YouTube link and try again.");
    return;
  }
  browser.runtime.sendNativeMessage(HOST, {
    url: url,
    title: ""
  }).then(function (reply) {
    notify((reply && reply.message) || "Download started. Check your Videos folder.");
  }).catch(function (err) {
    notify("Could not start the download: " + String((err && err.message) || err));
  });
}

browser.contextMenus.create({
  id: "sabyos-download-video",
  title: "Download video with sabyOS",
  contexts: ["video", "audio", "link", "page", "frame", "image"]
});

browser.contextMenus.onClicked.addListener(function (info, tab) {
  if (info.menuItemId !== "sabyos-download-video") return;
  startDownload(pickUrl(info, tab));
});

if (browser.browserAction && browser.browserAction.onClicked) {
  browser.browserAction.onClicked.addListener(function (tab) {
    startDownload(pickUrl({}, tab));
  });
}
