import assert from "node:assert/strict";
import {test} from "node:test";
import {blockedSite, watchTab} from "../chrome/features/source/index.js";

test("the selected tab stays hidden for known hosts and missing URL access", () => {
  const options = {sites: true, telegram: true};
  const check = (host, opts = options) => Boolean(blockedSite("https://" + host + "/", opts));
  for (const host of ["web.telegram.org", "web.telegram.org.", "t.me", "webz.telegram.org"]) {
    assert.ok(check(host));
    assert.equal(check(host, {sites: true}), false);
  }
  for (const host of ["www.pornhub.com", "hanime.tv", "x.ahen.me", "xvideos.com"]) {
    assert.ok(check(host));
    assert.equal(check(host, {telegram: true}), false);
  }
  for (const host of ["web.telegram.org.example.org", "nonet.me", "example.org/path/hanime.tv"]) {
    assert.equal(check(host), false);
  }
  assert.ok(blockedSite(undefined, options));
  for (const host of ["stake.com", "rollbit.com", "duelbits.com", "roobet.com", "blaze.com", "gamdom.com"]) {
    assert.ok(check(host, {gambling: true}));
    assert.equal(check(host), false);
  }
  assert.equal(check("mistake.com", {gambling: true}), false);
  assert.equal(blockedSite(undefined, {}), "");
});

test("navigation invalidates outstanding checks and only the captured tab can resume output", async () => {
  let listener, reason;
  const queries = [];
  const events = {
    addListener: fn => { listener = fn; },
    removeListener: fn => { if (fn === listener) listener = null; }
  };
  const tabs = {onUpdated: events, get: id => {
    assert.equal(id, 17);
    return new Promise(resolve => queries.push(resolve));
  }};
  const controller = new AbortController();
  const options = {telegram: true};
  const refresh = watchTab(tabs, 17, () => options, value => { reason = value; }, controller.signal);
  assert.ok(reason);
  listener(12, {status: "complete"});
  assert.equal(queries.length, 1);
  listener(17, {status: "loading"});
  queries.shift()({url: "https://example.org"});
  await Promise.resolve();
  assert.ok(reason);
  listener(17, {status: "complete"});
  queries.shift()({url: "https://web.telegram.org/k/"});
  await Promise.resolve();
  assert.match(reason, /Telegram/);
  const grant = refresh();
  queries.shift()({});
  await grant;
  assert.ok(reason);
  const known = refresh();
  queries.shift()({url: "https://example.org"});
  await known;
  assert.equal(reason, "");
  listener(17, {status: "loading"});
  assert.ok(reason);
  options.telegram = false;
  await refresh();
  assert.equal(reason, "");
  controller.abort();
  assert.equal(listener, null);
});
