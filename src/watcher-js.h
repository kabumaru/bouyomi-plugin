#pragma once
static const char *WATCHER_JS = R"JS(
(() => {
  const PORT = __PORT__, READ_NAME = __READ_NAME__, ENABLED = __ENABLED__;
  window.__bouyomi = { PORT, READ_NAME, ENABLED };
  if (window.__bouyomiHooked) return;
  window.__bouyomiHooked = true;

  const speak = (text) => {
    const c = window.__bouyomi;
    fetch(`http://localhost:${c.PORT}/Talk?text=${encodeURIComponent(text)}`, { mode: 'no-cors' })
      .catch((e) => console.warn('[bouyomi]', e));
  };
  window.__bouyomiSpeak = speak;

  const seen = new WeakSet();
  const handle = (raw) => {
    if (!window.__bouyomi.ENABLED || typeof raw !== 'string') return;
    let msg;
    try { msg = JSON.parse(raw); } catch { return; }
    const p = msg?.payload;
    if (msg?.type !== 'ably_chat_message' || p?.type !== 3) return; // 3 = コメント
    const m = p.commentMsg;
    if (!m || m.isInvisible) return;
    const body = typeof m.content === 'string' ? m.content.slice(0, 200) : '';
    if (!body) return;
    const name = m.displayUser?.displayName;
    speak(window.__bouyomi.READ_NAME && name ? `${name}さん、${body}` : body);
  };

  // チャット画面がWebSocketの受信データを読む瞬間を横から観測する
  const desc = Object.getOwnPropertyDescriptor(MessageEvent.prototype, 'data');
  Object.defineProperty(MessageEvent.prototype, 'data', {
    ...desc,
    get() {
      const value = desc.get.call(this);
      if (this.target instanceof WebSocket && !seen.has(this)) {
        seen.add(this);
        try { handle(value); } catch (e) { console.warn('[bouyomi]', e); }
      }
      return value;
    },
  });
})();
)JS";
