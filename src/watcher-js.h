#pragma once
static const char *WATCHER_JS = R"JS(
(() => {
  const PORT = __PORT__, READ_NAME = __READ_NAME__, ENABLED = __ENABLED__, KINDS = __KINDS__, TR = __TR__, VOLUME = __VOLUME__;
  window.__bouyomi = { PORT, READ_NAME, ENABLED, KINDS, TR, VOLUME };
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
      const text = m.content.slice(0, 200);
      const lang = detectLang(text);
      if (!lang || !c.TR.url || !c.TR[lang]) say(m.displayUser, text);
      else translate(text, lang).then((t) => say(m.displayUser, t), (e) => {
        console.warn('[bouyomi] translate', e);
        say(m.displayUser, text); // 翻訳できなければ原文を読む
      });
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

  // 日本語の文字コード(Shift_JIS)に無い漢字は中国語とみなす
  const jisKanji = (() => {
    const set = new Set();
    const d = new TextDecoder('shift_jis');
    for (let a = 0x88; a <= 0xea; a++) {
      if (a > 0x9f && a < 0xe0) continue;
      for (let b = 0x40; b <= 0xfc; b++) if (b !== 0x7f) for (const ch of d.decode(new Uint8Array([a, b]))) set.add(ch);
    }
    return set;
  })();
  const ZH_WORDS = /[你妳您們嗎呢吧啊喔哦啦很這麼沒她它]|什麼|謝謝|多謝|歡迎|早安|午安|晚安|加油|漂亮|好聽|好聴|好看|好棒|主播|哈哈|再見|大家好|我(?![慢流家儘々])|是(?![非正認])/;

  // 翻訳対象なら 'en' 'zh' 'ko'、それ以外(日本語や判断できないもの)は '' を返す
  const detectLang = (raw) => {
    const t = raw.normalize('NFKC').replace(/https?:\/\/\S+/g, '');
    const n = (re) => (t.match(re) || []).length;
    const kana = n(/[\u3041-\u3096\u30a1-\u30fa]/g);
    const hangul = n(/[\uac00-\ud7a3]/g);
    if (hangul > kana) return 'ko';
    if (kana) return '';
    const han = t.match(/[\u4e00-\u9fff]/g);
    if (han) return ZH_WORDS.test(t) || han.some((ch) => !jisKanji.has(ch)) ? 'zh' : '';
    const words = (t.match(/[A-Za-z']{2,}/g) || []).filter((w) => !/^(w+|lol|gg|ok)$/i.test(w));
    return words.length && !/[^\u0000-\u007f\p{P}\p{S}\p{M}\s\u200d]/u.test(t) ? 'en' : '';
  };

  const cache = new Map();
  const translate = async (text, lang) => {
    const key = `${lang}|${text}`;
    if (cache.has(key)) return cache.get(key);
    const url = `${window.__bouyomi.TR.url}?source=${lang}&text=${encodeURIComponent(text)}`;
    const res = await fetch(url, { credentials: 'omit', signal: AbortSignal.timeout(8000) });
    const out = (await res.json())?.text;
    if (typeof out !== 'string' || !out) throw new Error('empty result');
    if (cache.size >= 300) cache.delete(cache.keys().next().value);
    cache.set(key, out);
    return out;
  };
  window.__bouyomiTestTranslate = async () => {
    if (!window.__bouyomi.TR.url) return speak('翻訳用のURLが設定されていません');
    cache.clear();
    for (const [label, lang, text] of [['英語', 'en', 'Good evening'], ['中国語', 'zh', '晚上好'], ['韓国語', 'ko', '안녕하세요']]) {
      try { speak(`${label}、${await translate(text, lang)}`); }
      catch (e) { console.warn('[bouyomi] translate', e); speak(`${label}の翻訳に失敗しました`); }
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
