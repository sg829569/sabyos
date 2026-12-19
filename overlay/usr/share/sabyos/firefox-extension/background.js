/* sabyOS Video Downloader - adds "Download video with sabyOS" to the
 * right-click menu on videos, links and pages. It sends the address to the
 * sabyOS native helper, which runs yt-dlp and saves the file in ~/Videos.
 */
"use strict";

const HOST = "org.sabyos.videodownloader";
const VIDEO_SITES = /(youtube\.com|youtu\.be|vimeo\.com|twitch\.tv|dailymotion\.com|facebook\.com|instagram\.com|tiktok\.com|twitter\.com|x\.com)/i;

function pickUrl(info, tab) {
  const pageUrl = (info.pageUrl || (tab && tab.url) || "");
  const linkUrl = info.linkUrl || "";
  const srcUrl = info.srcUrl || "";

  // YouTube sends a blob: address in the video source. Use the page address.
  if (pageUrl && VIDEO_SITES.test(pageUrl)) {
    if (linkUrl && VIDEO_SITES.test(linkUrl)) return linkUrl;
    if (srcUrl && /^https?:/i.test(srcUrl) && !/googlevideo\.com/.test(srcUrl)) return srcUrl;
    return pageUrl;
  }
  if (linkUrl && /^https?:/i.test(linkUrl)) return linkUrl;
  if (srcUrl && /^https?:/i.test(srcUrl)) return srcUrl;
  if (pageUrl && /^https?:/i.test(pageUrl)) return pageUrl;
  return "";
}

function notify(message, title) {
  try {
    browser.notifications.create({
      type: "basic",
      iconUrl: browser.runtime.getURL("icons/icon96.png"),
      title: title || "sabyOS Video Downloader",
      message: message
    });
  } catch (e) {
    // Notifications are a nice-to-have; the download still runs.
  }
}

browser.contextMenus.create({
  id: "sabyos-download-video",
  title: "Download video with sabyOS",
  contexts: ["video", "audio", "link", "page", "frame", "image"]
});

browser.contextMenus.onClicked.addListener(function (info, tab) {
  if (info.menuItemId !== "sabyos-download-video") return;
  const url = pickUrl(info, tab);
  if (!url) {
    notify("This item has no video address.", "sabyOS Video Downloader");
    return;
  }
  browser.runtime.sendNativeMessage(HOST, {
    url: url,
    title: (tab && tab.title) || ""
  }).then(function (reply) {
    notify((reply && reply.message) || "Download started. Check your Videos folder.");
  }).catch(function (err) {
    notify("Could not start the download: " + err);
  });
});
