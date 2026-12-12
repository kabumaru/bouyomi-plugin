#pragma once
static const char *WATCHER_JS = R"JS(
(() => {
  const PORT = __PORT__, READ_NAME = __READ_NAME__, ENABLED = __ENABLED__, KINDS = __KINDS__;
  window.__bouyomi = { PORT, READ_NAME, ENABLED, KINDS };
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
    if (msg?.type !== 'ably_chat_message' || !p) return;
    const c = window.__bouyomi;
    const say = (user, action) => {
      const name = c.READ_NAME && user?.displayName;
      speak(name ? `${name}さん、${action}` : action);
    };
    if (p.type === 3) { // コメント
      const m = p.commentMsg;
      if (!m || m.isInvisible || typeof m.content !== 'string' || !m.content) return;
      say(m.displayUser, m.content.slice(0, 200));
    } else if ((p.type === 13 || p.type === 32) && c.KINDS.gift) { // ギフト・ラッキーバッグ
      const g = p.giftMsg;
      if (!g || g.isInvisible) return;
      giftName(g.giftID).then((n) => say(g.displayUser, n ? `ギフト、${n}を贈りました` : 'ギフトを贈りました'));
    } else if (p.type === 47 && c.KINDS.poke) { // Poke
      const k = p.pokeInfo;
      const me = new URLSearchParams(location.search).get('userID');
      // 配信者自身が送ったPokeは読まない
      if (!k?.sender || k.receiverGroup === 2 || k.sender.userID === me) return;
      say(k.sender, k.isPokeBack ? 'Pokeを返しました' : 'Pokeしました');
    } else if (p.type === 28 && c.KINDS.like) { // いいね
      const r = p.reactMsg;
      if (r?.type !== 2) return;
      say(r.userInfo || r.displayUser, 'いいねしました');
    } else if (p.type === 79 && c.KINDS.yell) { // エール(応援スコア)
      const r = p.laborReceiveRewardMsg;
      if (r?.value === undefined) return;
      say(r.userInfo, `エール、応援スコア${r.value}`);
    }
  };

  const giftName = async (giftID) => {
    if (!giftID) return '';
    try {
      const res = await fetch('/lapi', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ action: 'getGift', giftID }),
      });
      return (await res.json())?.name || '';
    } catch {
      return '';
    }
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
