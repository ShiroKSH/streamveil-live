async function handleCommand(command) {
  if (command === "cover-all") await chrome.runtime.sendMessage({blackout: true}).catch(() => {});
}

async function show(tab) {
  if (!Number.isInteger(tab.id)) return;
  const url = new URL(chrome.runtime.getURL("studio.html"));
  url.searchParams.set("tab", tab.id);
  const existing = (await chrome.runtime.getContexts({contextTypes: ["TAB"]}))
    .find(page => page.documentUrl === url.href);
  if (existing) {
    await chrome.windows.update(existing.windowId, {focused: true});
    await chrome.runtime.sendMessage({showPanel: url.href}).catch(() => {});
    return;
  }
  await chrome.windows.create({url: url.href, type: "popup", width: 1180, height: 740});
}

chrome.commands.onCommand.addListener(handleCommand);
chrome.action.onClicked.addListener(show);
