const adults = ["pornhub.com", "pornhub.org", "xvideos.com", "xhamster.com", "hanime.tv", "x.ahen.me"];
const chats = ["web.telegram.org", "webk.telegram.org", "webz.telegram.org", "t.me"];
const casinos = ["stake.com", "rollbit.com", "duelbits.com", "roobet.com", "blaze.com", "gamdom.com"];

export function blockedSite(raw, {telegram, sites, gambling}) {
  if (!telegram && !sites && !gambling) return "";
  try {
    const host = new URL(raw).hostname.toLowerCase().replace(/\.$/, "");
    const matches = domain => host === domain || host.endsWith("." + domain);
    if (telegram && chats.some(matches)) return "Telegram Web скрыт.";
    if (sites && adults.some(matches)) return "Сайт для взрослых скрыт.";
    if (gambling && casinos.some(matches)) return "Сайт из списка азартных игр Twitch скрыт.";
    return "";
  } catch {
    return "Нет доступа к адресу. Нажмите значок StreamVeil Live на исходной вкладке.";
  }
}

// activeTab is temporary. Never open a previous origin's frame on a late tabs.get result.
export function watchTab(tabs, id, settings, show, signal) {
  let sequence = 0;
  const refresh = async () => {
    const version = ++sequence;
    const options = settings();
    if (!options.telegram && !options.sites && !options.gambling) return show("");
    show("Проверяем адрес вкладки.");
    let current;
    try {
      current = await tabs.get(id);
    } catch { /* Missing access stays covered until the next toolbar click. */ }
    if (signal.aborted || version !== sequence) return;
    if (current?.status === "loading" || current?.pendingUrl) return;
    show(blockedSite(current?.url, options));
  };
  const changed = (tabId, info) => {
    if (id !== tabId || (!info.status && !info.url)) return;
    if (info.status === "loading") {
      sequence++;
      const {telegram, sites, gambling} = settings();
      if (telegram || sites || gambling) show("Переход на другую страницу.");
    } else refresh();
  };
  tabs.onUpdated.addListener(changed);
  signal.addEventListener("abort", () => tabs.onUpdated.removeListener(changed), {once: true});
  refresh();
  return refresh;
}
