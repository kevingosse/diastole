// Runs before a previewed UI's own code (never in an app). Gives the kit a clock it controls, and eyes.
(() => {
  // ---- the clock. Nothing moves unless `advance` is called, so a picture "at 120 ms" is always the same picture.
  const STEP = 1000 / 60;
  const real = { raf: requestAnimationFrame.bind(window), Date, timeout: setTimeout.bind(window), now: performance.now.bind(performance) };
  const epoch = Date.now(), timers = new Map(), started = new WeakMap();
  let now = 0, ids = 1, frames = new Map(), costs = [];
  performance.now = () => now;
  window.Date = class extends real.Date {
    constructor(...args) { if (args.length) super(...args); else super(epoch + now); }
    static now() { return epoch + now; }
  };
  const later = (run, ms, every) => { timers.set(ids, { at: now + Math.max(0, Number(ms) || 0), every, run }); return ids++; };
  window.setTimeout = (run, ms, ...args) => later(() => run(...args), ms);
  window.setInterval = (run, ms, ...args) => later(() => run(...args), ms, Math.max(1, Number(ms) || 0));
  window.clearTimeout = window.clearInterval = (id) => { timers.delete(id); };
  window.requestAnimationFrame = (run) => { frames.set(ids, run); return ids++; };
  window.cancelAnimationFrame = (id) => { frames.delete(id); };

  // ---- styles from the markup. The browser says nothing when it doesn't understand one: `20` for a width, `NaNpx`.
  const owners = new WeakMap(), given = new WeakMap();
  const noteStyle = (style, name, value) => {
    const e = owners.get(style);
    if (!e) return;
    if (!given.has(e)) given.set(e, new Map());
    given.get(e).set(name.trim(), String(value ?? "").replace(/!\s*important\s*$/, "").trim());
  };
  for (const { prototype } of [HTMLElement, SVGElement]) {
    const own = Object.getOwnPropertyDescriptor(prototype, "style");
    Object.defineProperty(prototype, "style", { ...own, get() { const style = own.get.call(this); owners.set(style, this); return style; } });
  }
  {
    const { prototype } = CSSStyleDeclaration, { setProperty, removeProperty } = prototype, text = Object.getOwnPropertyDescriptor(prototype, "cssText");
    const DECLARATIONS = /(?:[^;"'()]|"[^"]*"|'[^']*'|\((?:[^"'()]|"[^"]*"|'[^']*'|\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\))*\))+/g;
    prototype.setProperty = function (name, value, priority) { setProperty.call(this, name, value, priority); noteStyle(this, name, value); };
    prototype.removeProperty = function (name) { given.get(owners.get(this))?.delete(name); return removeProperty.call(this, name); };
    const { removeAttribute } = Element.prototype;
    Element.prototype.removeAttribute = function (name) { if (name === "style") given.delete(this); removeAttribute.call(this, name); };
    Object.defineProperty(prototype, "cssText", { ...text, set(css) {
      text.set.call(this, css);
      given.delete(owners.get(this));
      for (const part of String(css).match(DECLARATIONS) ?? []) if (part.includes(":")) noteStyle(this, part.slice(0, part.indexOf(":")), part.slice(part.indexOf(":") + 1));
    } });
  }
  /** Some names only exist with a prefix, and what this browser doesn't know at all is the check's business. */
  const understood = (name, value) => value === "" || CSS.supports(name, value) || CSS.supports(`-webkit-${name}`, value) || !CSS.supports(name, "inherit");
  const stylesOf = (e) => [...(given.get(e) ?? [])].filter(([, value]) => value).map(([name, value]) => ({ name, value, understood: understood(name, value) }));
  /** One example of each kind of value that the UI gave to its elements. */
  function styles() {
    const found = new Map();
    for (const e of document.querySelectorAll("*")) for (const style of stylesOf(e)) {
      const kind = `${style.name}: ${style.value.replace(/\d+(\.\d+)?(e-?\d+)?/g, "0")}`;
      if (found.size < 500 && !found.has(kind)) found.set(kind, { ...style, what: label(e) });
    }
    return [...found.values()];
  }

  // ---- the user's settings, if somebody wants to see others than those of this computer.
  const look = window.__look ?? {}, media = matchMedia.bind(window);
  const pretend = (query) => Object.entries(look).reduce((text, [name, value]) => text.replace(new RegExp(`\\(\\s*${name}\\s*(?::\\s*([\\w-]+)\\s*)?\\)`, "g"),
    (_, asked) => ((asked ? asked === value : value !== "no-preference") ? "(min-width: 0px)" : "(max-width: 0px)")), query);
  if (Object.keys(look).length) {
    window.matchMedia = (query) => media(pretend(query));
    const visit = (rules) => { for (const rule of rules) { if (rule.media) rule.media.mediaText = pretend(rule.media.mediaText); if (rule.cssRules) visit(rule.cssRules); } };
    addEventListener("DOMContentLoaded", () => {
      for (const sheet of document.styleSheets) visit(sheet.cssRules);
      const root = document.documentElement, scheme = look["prefers-color-scheme"], own = getComputedStyle(root).colorScheme;
      if (scheme && /light/.test(own) && /dark/.test(own)) root.style.setProperty("color-scheme", scheme, "important"); // for light-dark()
    });
  }

  /** Lets the browser finish what depends on real frames: layout observers, animation events. */
  const breathe = () => new Promise((done) => real.raf(() => real.timeout(done)));

  function runDue() {
    for (;;) {
      const due = [...timers].filter(([, t]) => t.at <= now).sort((a, b) => a[1].at - b[1].at)[0];
      if (!due) break;
      const [id, timer] = due;
      if (timer.every) timer.at += timer.every; else timers.delete(id);
      try { timer.run(); } catch (error) { console.error(error); }
    }
    const current = frames, begin = real.now();
    frames = new Map();
    if (mock?.frame) mock.frame(app, now / 1000);
    for (const run of current.values()) try { run(now); } catch (error) { console.error(error); }
    if (current.size) costs.push(real.now() - begin);
    share();
  }

  /** CSS transitions, CSS animations and element.animate() all show up here. We hold them and move them ourselves. */
  function moveAnimations() {
    for (const animation of document.getAnimations()) {
      if (animation.playState === "finished" && started.has(animation)) continue;
      if (!started.has(animation)) { started.set(animation, now); animation.pause(); if (animation instanceof CSSTransition) noteStart(animation); }
      const target = animation.effect?.target;
      if (animation instanceof CSSAnimation && target && getComputedStyle(target, animation.effect.pseudoElement).animationPlayState.includes("paused")) { started.set(animation, now - (animation.currentTime ?? 0)); continue; }
      const time = now - started.get(animation), end = animation.effect?.getComputedTiming().endTime ?? 0;
      if (time >= end) animation.finish(); else animation.currentTime = time;
    }
  }

  // A transition starts from the beginning when its value changes again. If that happens all the time, it stays behind.
  const starts = new WeakMap();
  function noteStart({ effect, transitionProperty }) {
    if (!starts.has(effect.target)) starts.set(effect.target, {});
    const all = starts.get(effect.target), name = transitionProperty + (effect.pseudoElement ?? ""), last = all[name], again = last && now < last.end;
    all[name] = { first: again ? last.first : now, times: again ? last.times + 1 : 0, latest: now, end: now + effect.getComputedTiming().endTime };
  }
  /** The transitions of an element that keep starting over, and how far behind that keeps them, in ms. */
  function lagging(e) {
    return e.getAnimations().flatMap((animation) => {
      const name = animation.transitionProperty, run = name && starts.get(e)?.[name];
      if (!run || run.times < 12) return [];
      const every = (run.latest - run.first) / run.times, at = animation.currentTime;
      animation.currentTime = every;
      const part = animation.effect.getComputedTiming().progress;
      animation.currentTime = at;
      return [{ name, every, behind: part > 0 ? Math.round((every * (1 - part)) / part) : Infinity }];
    });
  }

  /** `quick` shows only every sixth step to the browser: enough to let things settle, six times faster. */
  async function advance(ms, quick) {
    const end = now + ms;
    moveAnimations();
    for (let step = 1; now < end - 0.001; step++) {
      now = Math.min(end, now + STEP);
      // In a browser's order: what moves already has come further when the scripts run, and what they start begins now.
      moveAnimations();
      runDue();
      if (quick && step % 6 !== 0) continue;
      await breathe();
      moveAnimations();
    }
    moveAnimations();
    await breathe();
    return now;
  }

  /** Elements on their way somewhere. Endless animations don't count: they're how the element always looks. */
  const onItsWay = (e, moving = inMotion()) => e !== null && (moving.has(e) || onItsWay(e.parentElement, moving));
  const inMotion = () => new Set(document.getAnimations().filter((a) => a.playState !== "finished" && Number.isFinite(a.effect?.getComputedTiming().endTime)).map((a) => a.effect.target));

  /** Goes on until everything the last action set off has come to an end, but not for longer than `most` ms. */
  async function rest(most) {
    const changes = new MutationObserver(() => {});
    changes.observe(document.body, { attributes: true, characterData: true, childList: true, subtree: true });
    for (let passed = 0, still = 0; passed < most && still < 200; passed += 50) {
      await advance(50, true);
      still = changes.takeRecords().length || inMotion().size ? 0 : still + 50;
    }
    changes.disconnect();
  }

  // ---- the app, played by app.mock.ts when there is one. Without it, data only changes through `set`.
  let mock, app, sent = {}, deliver, streams = {};
  function connect(onMessage, onStreams) {
    deliver = onMessage;
    return [(message) => {
      if (message.t === "start") {
        app = structuredClone(message.data);
        for (const name in app) sent[name] = JSON.stringify(app[name]);
        for (const name in streams) app[name] = streams[name];
        mock = globalThis.__mock?.default(app);
      }
      onMessage(message);
    }, (numbers, places) => {
      const own = new Float32Array(numbers);
      for (const [name, [offset, length]] of Object.entries(places)) { streams[name] = own.subarray(offset, offset + length); if (app) app[name] = streams[name]; }
      onStreams(own, places);
    }];
  }
  /** Tells the UI what the pretend app changed. */
  function share() {
    for (const name in sent) {
      const text = JSON.stringify(app[name]);
      if (text === sent[name]) continue;
      sent[name] = text;
      deliver({ t: "set", p: name, v: JSON.parse(text) });
    }
  }
  /** The UI's kept state, the way the runtime gets it before a swap. */
  let kept;
  const keep = () => new Promise((done) => { kept = done; deliver({ t: "keep" }); });
  /** Returns what the preview program should hear: it only lists calls, the answers come from here. */
  function sentByUi(message) {
    if (message.t === "state") kept?.(message.v);
    if (message.t !== "call" || !mock) return message;
    queueMicrotask(async () => {
      try {
        const value = await mock[message.m]?.(...message.a);
        share();
        if (message.id) deliver({ t: "ret", id: message.id, v: value ?? null });
      } catch (error) {
        if (message.id) deliver({ t: "fail", id: message.id, e: String(error.message ?? error) });
        else console.error("app.mock.ts:", error);
      }
    });
    return { ...message, id: undefined };
  }
  function set(path, value) {
    const keys = path.match(/[^.[\]]+/g), name = keys[0], last = keys.pop();
    if (!(name in sent)) return `set: the app has no data called '${name}'. It has: ${Object.keys(sent).join(", ")}`;
    const parent = keys.reduce((object, key) => object?.[key], app);
    if (typeof parent !== "object" || parent === null) return `set: ${path} leads nowhere`;
    parent[last] = value;
    share();
  }

  // ---- finding and describing elements
  const label = (e) => {
    if (!e || e === document) return "nothing";
    const classes = [...(e.classList ?? [])].filter((c) => !c.startsWith("svelte-"));
    return `<${e.localName}${classes.length ? `.${classes.join(".")}` : ""}>${ownText(e) ? ` "${ownText(e).slice(0, 30)}"` : e.getAttribute?.("aria-label") ? ` "${e.getAttribute("aria-label")}"` : ""}`;
  };
  const ownText = (e) => [...e.childNodes].filter((n) => n.nodeType === 3).map((n) => n.data.trim()).join(" ").trim();
  const round = (n) => Math.round(n * 10) / 10;

  /** A CSS selector, or a text in quotes: the elements with exactly this text or label, or else the smallest that contain it. A selector may have quotes, too. */
  function find(target) {
    const text = /^(["'])(.*)\1$/s.exec(target.trim())?.[2];
    if (text === undefined) return [...document.querySelectorAll(target)];
    // "Next" is always a text. "chrome.exe" and "nav a" could be both.
    if (/[^\w-]/.test(text)) try { const all = document.querySelectorAll(text); if (all.length) return [...all]; } catch {}
    const texts = (e) => [e.textContent, e.getAttribute("aria-label"), e.placeholder].map((t) => (t ?? "").replace(/\s+/g, " "));
    const has = (e) => texts(e).some((t) => t.includes(text));
    const all = [...document.body.querySelectorAll("*")].filter((e) => !/^(script|style)$/.test(e.localName) && has(e) && ![...e.children].some(has));
    const exact = all.filter((e) => texts(e).some((t) => t.trim() === text));
    return exact.length ? exact : all;
  }
  const nothing = (target) => ({ error: `nothing matches ${target}`, hint: /^["'.#[:*]/.test(target) || !find(`"${target}"`).length ? similar(target) : `for a text, use quotes: "${target}"` });

  function locate(target) {
    let all;
    try { all = find(target); } catch { return { error: `'${target}' is not a valid selector` }; }
    if (!all.length) return nothing(target);
    const shown = all.find((e) => { const b = e.getBoundingClientRect(); return b.width > 0 && b.height > 0; });
    if (!shown) return { error: `${target} matches ${all.length} element${all.length > 1 ? "s" : ""}, but nothing with a size` };
    let box = shown.getBoundingClientRect();
    if (box.bottom < 0 || box.right < 0 || box.top > innerHeight || box.left > innerWidth || clippedAway(shown, box)) { shown.scrollIntoView({ block: "center", behavior: "instant" }); box = shown.getBoundingClientRect(); }
    const x = box.x + box.width / 2, y = box.y + box.height / 2, hit = document.elementFromPoint(x, y);
    const reached = hit && (shown.contains(hit) || (hit.contains(shown) && getComputedStyle(shown).pointerEvents === "none"));
    const why = reached ? "" : x < 0 || y < 0 || x > innerWidth || y > innerHeight ? `can't reach ${label(shown)}: it's outside of the window, which is ${innerWidth} x ${innerHeight}`
      : hit?.contains(shown) ? `goes past ${label(shown)} to ${label(hit)}: at its centre there's nothing of it, or it's cut off there` : `lands on ${label(hit)}, which covers ${label(shown)}`;
    return { count: all.length, box: [box.x, box.y, box.width, box.height], x, y, what: label(shown), why, moving: onItsWay(shown) };
  }

  function clippedAway(e, box) {
    for (let p = e.parentElement; p && p !== document.body; p = p.parentElement) {
      if (getComputedStyle(p).overflow === "visible") continue;
      const b = p.getBoundingClientRect();
      if (box.bottom <= b.top || box.top >= b.bottom || box.right <= b.left || box.left >= b.right) return true;
    }
    return false;
  }

  // Whoever looked for a text wants to see texts, and for a class, classes.
  function similar(target) {
    const texts = /^["'](?![.#[:*])/.test(target), kind = texts ? "texts" : "classes";
    const names = texts
      ? new Set([...document.querySelectorAll("button, a, input, select, textarea, label, summary, [aria-label], [role]")]
          .map((e) => ((e.getAttribute("aria-label") ?? "") || e.placeholder || e.textContent).replace(/\s+/g, " ").trim()).filter((t) => t && t.length < 50))
      : new Set([...document.querySelectorAll("[class]")].flatMap((e) => [...e.classList]).filter((c) => !c.startsWith("svelte-")));
    const words = target.toLowerCase().match(/[a-z]{3,}/g) ?? [];
    const near = [...names].filter((n) => words.some((w) => n.length > 2 && (n.toLowerCase().includes(w) || w.includes(n.toLowerCase())))).slice(0, 8);
    const list = (some) => some.map((n) => (texts ? JSON.stringify(n) : `.${n}`)).join(" ");
    return near.length ? `similar ${kind} on the page: ${list(near)}` : `${kind} on the page: ${list([...names].slice(0, 25))}`;
  }

  // ---- mistakes that are easy to miss in a picture
  function lint() {
    const found = [];
    const add = (kind, e, text) => { if (found.filter((f) => f.kind === kind).length < 8) found.push({ kind, what: label(e), text }); };
    const pictures = [...document.querySelectorAll("canvas, img, svg")].map((e) => e.getBoundingClientRect());
    const moving = inMotion();
    for (const e of moving) for (const { name, every, behind } of lagging(e)) if (behind > 100) add("lagging transition", e, `${name} changes ${often(every)} and its transition starts over each time, which keeps it ${behind} ms behind. Leave the transition of ${name} out`);
    for (const e of document.body.querySelectorAll("*")) {
      if ((e.closest("svg") && e.localName !== "svg") || onItsWay(e, moving)) continue; // only for a moment what it is now
      const style = getComputedStyle(e), box = e.getBoundingClientRect();
      if (style.display === "none" || style.visibility !== "visible" || !e.checkVisibility({ opacityProperty: true })) continue;
      const text = ownText(e);
      if (text && style.overflowX !== "visible" && style.textOverflow !== "ellipsis" && e.scrollWidth > e.clientWidth + 1 && e.clientWidth > 0) add("clipped text", e, `needs ${e.scrollWidth}px, has ${e.clientWidth}px`);
      if (text && style.overflowY === "hidden" && e.scrollHeight > e.clientHeight + 2 && style.webkitLineClamp === "none" && e.clientHeight > 0) add("clipped text", e, `needs ${e.scrollHeight}px of height, has ${e.clientHeight}px`);
      if ((box.height < 1 || box.width < 1) && style.position !== "absolute" && e.textContent.trim().length > 1 && style.overflow !== "visible") add("collapsed", e, `is ${round(box.width)} x ${round(box.height)} and hides its content${style.flexBasis === "0px" ? `: flex-basis is 0 (${style.flex}) and there is no space to grow into` : ""}`);
      if (box.width > 1 && box.height > 1 && text && !e.closest("button, a, input") && (box.right > innerWidth + 2 || box.bottom > innerHeight + 2) && !scrollable(e)) add("outside the window", e, `ends at ${Math.round(box.right)}, ${Math.round(box.bottom)} in a ${innerWidth} x ${innerHeight} window, and nothing scrolls`);
      if (text && box.top < innerHeight && box.bottom > 0) {
        const c = contrast(e, style, pictures);
        if (c && c.ratio < (parseFloat(style.fontSize) >= 24 ? 2.5 : 3.5)) add("low contrast", e, `${c.ratio.toFixed(1)}:1, ${c.text} on ${c.back}`);
      }
    }
    return found;
  }

  const often = (every) => (every < 25 ? "on every frame" : `every ${Math.round(every)} ms`);

  function scrollable(e) {
    for (let p = e.parentElement; p; p = p.parentElement) {
      const s = getComputedStyle(p);
      if (/auto|scroll/.test(s.overflowY + s.overflowX) && (p.scrollHeight > p.clientHeight || p.scrollWidth > p.clientWidth)) return true;
    }
    return false;
  }

  const paint = Object.assign(document.createElement("canvas"), { width: 1, height: 1 }).getContext("2d", { willReadFrequently: true });
  function rgba(color) {
    paint.clearRect(0, 0, 1, 1);
    paint.fillStyle = color;
    paint.fillRect(0, 0, 1, 1);
    const [r, g, b, a] = paint.getImageData(0, 0, 1, 1).data;
    return [r, g, b, a / 255];
  }
  const over = (top, back) => [0, 1, 2].map((i) => top[i] * top[3] + back[i] * (1 - top[3]));
  const light = (c) => c.slice(0, 3).map((v) => v / 255).map((v) => (v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4)).reduce((sum, v, i) => sum + v * [0.2126, 0.7152, 0.0722][i], 0);
  /** Null when there's a picture, a gradient or an effect behind the text: then only eyes can tell. */
  function contrast(e, style, pictures) {
    for (let p = e; p; p = p.parentElement) {
      const s = getComputedStyle(p);
      if (s.mixBlendMode !== "normal" || Number(s.opacity) < 1 || s.filter !== "none") return null;
    }
    const box = e.getBoundingClientRect();
    if (pictures.some((b) => b.left < box.right && b.right > box.left && b.top < box.bottom && b.bottom > box.top)) return null;
    const stack = document.elementsFromPoint(box.x + Math.min(box.width / 2, 20), box.y + box.height / 2), layers = [];
    if (!stack.includes(e)) return null;
    let back;
    for (const below of stack.slice(stack.indexOf(e))) {
      const s = getComputedStyle(below), c = rgba(s.backgroundColor);
      if (s.backgroundImage !== "none" || s.backgroundClip === "text") return null;
      if (c[3] >= 0.99) { back = c.slice(0, 3); break; }
      if (c[3] > 0) layers.unshift(c);
    }
    back = layers.reduce((under, layer) => over(layer, under), back ?? [255, 255, 255]);
    const text = over(rgba(style.color), back), a = light(text), b = light(back);
    const hex = (c) => `#${c.map((v) => Math.round(v).toString(16).padStart(2, "0")).join("")}`;
    return { ratio: (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05), text: hex(text), back: hex(back) };
  }

  // ---- why an element looks the way it does
  /** Style rules in the order of the compiled stylesheet: the kit knows the source line of each number. */
  function* rules(list, counter, context = [], parent = null) {
    for (const rule of list) {
      if (rule instanceof CSSStyleRule) {
        const text = rule.selectorText, number = counter.next++;
        const selector = !parent ? text : text.includes("&") ? text.replaceAll("&", `:is(${parent.selector})`) : `:is(${parent.selector}) ${text}`;
        const found = { style: rule.style, number, selector, context };
        yield found;
        yield* rules(rule.cssRules, counter, context, found);
      } else if (globalThis.CSSNestedDeclarations && rule instanceof CSSNestedDeclarations) {
        yield { ...parent, style: rule.style, context }; // declarations written after a nested rule
      } else if (rule.cssRules && !(rule instanceof CSSKeyframesRule)) yield* rules(rule.cssRules, counter, [...context, `@${rule.constructor.name.replace(/^CSS|Rule$/g, "").toLowerCase()} ${rule.conditionText ?? rule.containerQuery ?? ""}`.trim()], parent);
    }
  }
  function specificity(selector) {
    const flat = selector.replace(/:where\((?:[^()]|\([^()]*\))*\)/g, "").replace(/:(?:is|not|has)\(/g, " ").replace(/"[^"]*"/g, "");
    return (flat.match(/#[\w-]+/g)?.length ?? 0) * 1e4 + (flat.match(/\.[\w-]+|\[[^\]]*\]|(?<!:):(?!:)[\w-]+/g)?.length ?? 0) * 100 + (flat.match(/::[\w-]+|(?:^|[\s>+~(,])[a-z][\w-]*/gi)?.length ?? 0);
  }

  function explain(target) {
    const all = find(target);
    if (!all.length) return nothing(target);
    const e = all[0], style = getComputedStyle(e), parent = e.parentElement, above = getComputedStyle(parent), box = e.getBoundingClientRect(), outer = parent.getBoundingClientRect();
    const winners = {};
    const offer = (name, value, from) => { const old = winners[name]; if (!old || from.weight >= old.from.weight) winners[name] = { value, from, beaten: [...(old?.beaten ?? []), ...(old ? [{ value: old.value, from: old.from }] : [])] }; else old.beaten.push({ value, from }); };
    const counter = { next: 0 };
    const sheet = [...document.styleSheets].find((s) => s.href?.endsWith("/ui.css"));
    for (const { style: own, number, selector, context } of sheet ? rules(sheet.cssRules, counter) : []) {
      const plain = selector.split(",").filter((part) => !/::/.test(part) && matches(e, part));
      if (!plain.length || context.some((c) => (c.startsWith("@media") && !matchMedia(c.slice(7)).matches) || (c.startsWith("@supports") && !CSS.supports(c.slice(10))))) continue;
      const weight = Math.max(...plain.map(specificity)) * 1e5 + number;
      const from = { rule: number, selector: plain[0].replace(/\.svelte-[\w-]+/g, "").replace(/:where\(\)/g, "").trim(), context };
      for (const [name, value, important] of written(own)) offer(name, value, { ...from, weight: weight + (important ? 1e12 : 0) });
    }
    for (const [name, value] of written(e.style)) offer(name, value, { inline: true, weight: 1e11 });
    const chain = [], clippers = [], stacking = [];
    for (let p = e; p && p !== document.documentElement; p = p.parentElement) {
      const s = p === e ? style : getComputedStyle(p);
      if (s.opacity !== "1") chain.push(`${label(p)} ${round(Number(s.opacity))}`);
      if (s.zIndex !== "auto" || s.transform !== "none" || s.filter !== "none" || s.isolation === "isolate" || s.scale !== "none" || s.translate !== "none" || s.rotate !== "none") stacking.push(`${label(p)}${s.zIndex !== "auto" ? ` z-index ${s.zIndex}` : ""}${s.transform !== "none" ? " transform" : ""}${s.filter !== "none" ? " filter" : ""}`);
      if (p !== e && s.overflow !== "visible") { const b = p.getBoundingClientRect(); if (box.right > b.right + 0.5 || box.bottom > b.bottom + 0.5 || box.left < b.left - 0.5 || box.top < b.top - 0.5) clippers.push(label(p)); }
    }
    // What lies above it has nothing to do with whether it takes clicks.
    const through = style.pointerEvents === "none", own = e.getAttribute("style");
    if (through) e.style.setProperty("pointer-events", "auto", "important");
    const hit = document.elementFromPoint(box.x + box.width / 2, box.y + box.height / 2);
    // The attribute is only written when somebody reads it. Without that, removing it leaves an empty one.
    if (through && own === null) { e.getAttribute("style"); e.removeAttribute("style"); } else if (through) e.setAttribute("style", own);
    const late = lagging(e);
    return {
      through, given: stylesOf(e), ruleCount: counter.next, count: all.length, what: label(e), box: [box.x, box.y, box.width, box.height].map(round), size: [e.offsetWidth, e.offsetHeight], display: style.display, position: style.position,
      margin: style.margin, padding: style.padding, border: style.borderWidth, flex: style.flex, alignSelf: style.alignSelf,
      parent: { what: label(parent), display: above.display, direction: above.flexDirection, justify: above.justifyContent, align: above.alignItems, columns: above.gridTemplateColumns, rows: above.gridTemplateRows, gap: above.gap, box: [outer.width, outer.height].map(round), children: parent.children.length },
      scroll: [e.scrollWidth, e.clientWidth, e.scrollHeight, e.clientHeight], overflow: style.overflow, clippers, opacity: chain, stacking,
      covered: hit && !e.contains(hit) && !hit.contains(e) ? label(hit) : null, visible: e.checkVisibility({ opacityProperty: true, visibilityProperty: true }),
      declarations: Object.entries(winners).map(([name, w]) => ({ name, value: w.value, computed: style.getPropertyValue(name), from: w.from, beaten: w.beaten.slice(-2) })),
      animations: e.getAnimations().map((a) => {
        const lag = late.find((l) => l.name === a.transitionProperty), all = a.effect.getComputedTiming().endTime;
        return lag ? `${lag.name} starts over ${often(lag.every)}, with ${all} ms to go. That keeps it ${lag.behind} ms behind` : `${a.animationName ?? a.transitionProperty ?? "script"} at ${Math.round(a.currentTime ?? 0)} ms of ${all}`;
      }),
    };
  }
  // Longest first, so that `border` is tried before `border-width`.
  const SHORTHANDS = "background border border-top border-right border-bottom border-left border-width border-style border-color border-radius outline margin padding inset gap overflow flex flex-flow grid grid-template grid-area grid-row grid-column place-items place-content place-self font transition animation text-decoration list-style mask border-image container scroll-margin scroll-padding".split(" ");
  /** A rule's declarations the way people write them: `padding: 0 16px` instead of four longhands. */
  function written(style) {
    const left = new Set(style), result = [];
    const box = document.createElement("div").style;
    for (const name of SHORTHANDS) {
      const value = style.getPropertyValue(name);
      if (!value) continue;
      box.cssText = "";
      box.setProperty(name, value);
      const parts = [...box];
      if (!parts.length || !parts.every((part) => left.has(part))) continue;
      parts.forEach((part) => left.delete(part));
      result.push([name, value, style.getPropertyPriority(parts[0]) !== ""]);
    }
    for (const name of left) if (style.getPropertyValue(name)) result.push([name, style.getPropertyValue(name), style.getPropertyPriority(name) !== ""]);
    return result;
  }
  const matches = (e, selector) => { try { return e.matches(selector); } catch { return false; } };

  const focused = () => ({ what: label(document.activeElement), value: document.activeElement?.value });
  function cost() {
    const sorted = costs.sort((a, b) => a - b), at = (part) => Math.round((sorted[Math.floor(sorted.length * part)] ?? 0) * 10) / 10;
    costs = [];
    return { typical: at(0.5), worst: at(0.98) };
  }

  globalThis.__preview = { connect, keep, sent: sentByUi, advance, rest, set, locate, focused, lint, styles, explain, cost };
})();
