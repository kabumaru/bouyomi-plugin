#pragma once
static const char *WATCHER_JS = R"JS(
(() => {
  const PORT = __PORT__, READ_NAME = __READ_NAME__, ENABLED = __ENABLED__, KINDS = __KINDS__, VOLUME = __VOLUME__;
  window.__bouyomi = { PORT, READ_NAME, ENABLED, KINDS, VOLUME };
  if (window.__bouyomiHooked) return;
  window.__bouyomiHooked = true;

  // volume: 0~100。負の値なら指定せず、棒読みちゃん側の音量に従う
  const speak = (text, volume = window.__bouyomi.VOLUME) => {
    const c = window.__bouyomi;
    const vol = volume >= 0 ? `&volume=${volume}` : '';
    fetch(`http://localhost:${c.PORT}/Talk?text=${encodeURIComponent(text)}${vol}`, { mode: 'no-cors' })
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
      queueGift(g);
    } else if (p.type === 47 && c.KINDS.poke) { // Poke
      const k = p.pokeInfo;
      const me = new URLSearchParams(location.search).get('userID');
      if (!k) return;
      const streamerSent = k.receiverGroup === 2 || (me && k.sender?.userID === me);
      if (k.receiverGroup === 2) speak('ライバーが全員にPokeしました');
      else if (streamerSent) {
        const to = c.READ_NAME && k.receiver?.displayName;
        speak(to ? `ライバーが${to}さんにPokeしました` : 'ライバーがPokeしました');
      } else if (k.sender) say(k.sender, k.isPokeBack ? 'Pokeを返しました' : 'Pokeしました');
    } else if (p.type === 28 && c.KINDS.like) { // いいね
      const r = p.reactMsg;
      if (r?.type !== 2) return;
      say(r.userInfo || r.displayUser, 'いいねしました');
    } else if (p.type === 18) { // 参加・シェア(シェアは本文から推定)
      const m = p.commentMsg;
      if (!m || m.isInvisible) return;
      if (/シェア|共有|share|分享/i.test(m.content || '')) {
        if (c.KINDS.share) say(m.displayUser, 'シェアしました');
      } else if (c.KINDS.join && firstJoin(m.displayUser)) say(m.displayUser, '参加しました');
    } else if (p.type === 27 && c.KINDS.join) { // 入室アニメーション付きの参加
      const m = p.subscriberEnterMsg || p.enterAnimationMsg;
      if (m && firstJoin(m)) say(m, '参加しました');
    } else if (p.type === 79 && c.KINDS.yell) { // エール(応援スコア)
      const r = p.laborReceiveRewardMsg;
      if (r?.value === undefined) return;
      const score = Number(r.value);
      const label = score === 1 ? 'ナイスエール' : score === 10 ? 'フルエール' : '';
      if (label) {
        // 「Aさんがナイスエール」の形で読む(名前OFFなら「ナイスエール」のみ)
        const name = c.READ_NAME && r.userInfo?.displayName;
        speak(name ? `${name}さんが${label}` : label);
      } else {
        say(r.userInfo, `エール、応援スコア${r.value}`);
      }
    }
  };

  // 同じ人の参加通知が2種類届いても1回だけ読む
  const joined = new Map();
  const firstJoin = (user) => {
    const key = user?.userID || user?.displayName;
    if (!key) return false;
    const last = joined.get(key) || 0;
    joined.set(key, Date.now());
    return Date.now() - last > 10000;
  };

  // 同じ人が同じギフトを続けて送っている間は数えて、途切れたら「ギフト名+個数」をまとめて読む
  const GIFT_WINDOW_MS = 2000; // この時間、同じギフトが来なければ「途切れた」とみなす
  const pendingGifts = new Map();
  const queueGift = (g) => {
    const user = g.displayUser;
    const key = `${user?.userID || user?.displayName || ''}|${g.giftID || ''}`;
    let e = pendingGifts.get(key);
    if (!e) {
      e = { count: 0, user, name: giftName(g.giftID), timer: 0 };
      pendingGifts.set(key, e);
    }
    e.count += 1;
    clearTimeout(e.timer);
    e.timer = setTimeout(async () => {
      pendingGifts.delete(key);
      const n = await e.name;
      const what = n || 'ギフト';
      if (e.count === 1) {
        speak_(e.user, n ? `ギフト、${n}を贈りました` : 'ギフトを贈りました');
      } else {
        speak_(e.user, `ギフト、${what}を${e.count}個贈りました`);
      }
    }, GIFT_WINDOW_MS);
  };
  const speak_ = (user, action) => {
    const name = window.__bouyomi.READ_NAME && user?.displayName;
    speak(name ? `${name}さん、${action}` : action);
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
