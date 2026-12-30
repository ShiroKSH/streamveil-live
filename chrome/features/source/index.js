export {blockedSite, watchTab} from "./visibility.js";

export async function capture(tab, video, signal) {
  if (!/^\d+$/.test(tab) || !globalThis.chrome?.tabCapture)
    throw new Error("Откройте нужную вкладку и нажмите на значок StreamVeil Live в панели расширений.");
  const id = await chrome.tabCapture.getMediaStreamId({targetTabId: Number(tab)});
  signal.throwIfAborted();
  const stream = await navigator.mediaDevices.getUserMedia({
    video: {mandatory: {
      chromeMediaSource: "tab", chromeMediaSourceId: id,
      maxWidth: 1920, maxHeight: 1080, maxFrameRate: 60
    }},
    audio: false
  });
  const stop = () => {
    for (const track of stream.getTracks()) track.stop();
    video.srcObject = null;
  };
  if (signal.aborted) {
    stop();
    signal.throwIfAborted();
  }
  signal.addEventListener("abort", stop, {once: true});
  video.muted = true;
  video.srcObject = stream;
  await video.play();
  const track = stream.getVideoTracks()[0];
  if (track?.readyState !== "live") throw new Error("Захват вкладки завершён.");
  return track;
}
