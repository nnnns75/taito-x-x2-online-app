// Réglages « Scanlines » et « Jeu en ligne » ajoutés à la page d'un jeu du launcher (injecté par x2-utf8fix.so).
// Il écrit X2FIX_SCANLINES / X2FIX_SCANLINES_LINES dans le champ Environnement, que le launcher enregistre.
(() => {
  if (window.__x2sl) return;
  window.__x2sl = true;
  const RX = /^\s*X2FIX_SCANLINES(_LINES)?\s*=/;
  const envBox = () => document.querySelector('textarea[placeholder="X2_TOUCH=0"],textarea[placeholder="SA_FPS=60"]');
  const parse = (t) => {
    const f = t.match(/^\s*X2FIX_SCANLINES\s*=\s*(\d+)/m), l = t.match(/^\s*X2FIX_SCANLINES_LINES\s*=\s*(\d+)/m);
    return { on: !!f && +f[1] > 0, force: f && +f[1] > 0 ? +f[1] : 50, lines: l ? +l[1] : 240 };
  };
  const setEnv = (ta, rx, lines) => {
    const keep = ta.value.split("\n").filter((x) => !rx.test(x));
    while (keep.length && !keep[keep.length - 1].trim()) keep.pop();
    keep.push(...lines);
    Object.getOwnPropertyDescriptor(HTMLTextAreaElement.prototype, "value").set.call(ta, keep.join("\n"));
    ta.dispatchEvent(new Event("input", { bubbles: true })); // onChange de React
    setTimeout(() => { ta.focus({ preventScroll: true }); ta.blur(); }, 30); // onBlur : enregistre
  };
  const write = (ta, st) => setEnv(ta, RX, st.on ? ["X2FIX_SCANLINES=" + st.force, "X2FIX_SCANLINES_LINES=" + st.lines] : []);
  // Jeu en ligne : X2NET_MODE / X2NET_PEER / X2NET_DELAY (X2NET_PORT, si présent, est gardé)
  const NRX = /^\s*X2NET_(MODE|PEER|DELAY|NAME)\s*=/;
  const nparse = (t) => {
    const g = (k) => { const m = t.match(new RegExp("^\\s*X2NET_" + k + "\\s*=(.*)$", "m")); return m ? m[1].trim() : ""; };
    const mode = g("MODE");
    return { mode: mode === "host" || mode === "join" ? mode : "off", peer: g("PEER"), delay: +g("DELAY") || 3, name: g("NAME") };
  };
  const nwrite = (ta, st) => setEnv(ta, NRX, st.mode === "off" ? [] :
    ["X2NET_MODE=" + st.mode, ...(st.peer ? ["X2NET_PEER=" + st.peer] : []), "X2NET_DELAY=" + st.delay, ...(st.name ? ["X2NET_NAME=" + st.name] : [])]);
  // Classement (façon Tekken 7) : noms, points par rang (comme x2-utf8fix.c), planche window.__x2ranks (4 col. de 240x90)
  const RK_NAMES = ["Beginner", "9th kyu", "8th kyu", "7th kyu", "6th kyu", "5th kyu", "4th kyu", "3rd kyu", "2nd kyu", "1st kyu",
    "1st dan", "2nd dan", "3rd dan", "Initiate", "Mentor", "Expert", "Grand Master", "Brawler", "Marauder", "Fighter", "Vanguard",
    "Warrior", "Vindicator", "Juggernaut", "Usurper", "Vanquisher", "Destroyer", "Savior", "Overlord", "Genbu", "Byakko", "Seiryu", "Suzaku",
    "Mighty Ruler", "Revered Ruler", "Divine Ruler", "Eternal Ruler", "Fujin", "Raijin", "Yaksa", "Ryujin", "Emperor", "Tekken King",
    "Tekken God", "True Tekken God", "Tekken God Prime"];
  const rkNeed = (r) => r === 0 ? 100 : r <= 9 ? 200 : r <= 12 ? 300 : r <= 16 ? 450 : r <= 20 ? 600 : r <= 24 ? 750 : r <= 28 ? 900 : r <= 32 ? 1050 : r <= 36 ? 1200 : r <= 40 ? 1350 : 1500;
  const rkOrd = (k) => k % 100 >= 11 && k % 100 <= 13 ? "th" : ["th", "st", "nd", "rd"][k % 10] || "th";
  const rkLabel = (r) => r <= 0 ? "Beginner" : r <= 9 ? (10 - r) + rkOrd(10 - r) + " kyu" : (r - 9) + rkOrd(r - 9) + " Dan";
  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt) e.textContent = txt; return e; };
  const build = () => {
    const row = el("div", "flex flex-col items-stretch gap-3 px-5 py-3.5 sm:flex-row sm:items-center sm:justify-between sm:gap-6");
    row.dataset.x2sl = "1";
    const txt = el("div", "min-w-0");
    txt.append(el("div", "text-sm font-medium", "Scanlines (effet CRT)"),
      el("div", "mt-0.5 text-xs leading-relaxed text-muted-foreground",
        "Lignes de balayage par-dessus l'image, comme sur une borne (rendu Vulkan). Pris en compte au prochain lancement."));
    const ctl = el("div", "flex min-w-0 shrink-0 flex-wrap items-center gap-2");
    const on = el("input"); on.type = "checkbox"; on.style.cssText = "width:20px;height:20px;accent-color:var(--primary);cursor:pointer";
    const force = el("input"); force.type = "range"; force.min = 10; force.max = 100; force.step = 5; force.style.cssText = "width:110px;accent-color:var(--primary)";
    const pct = el("span", "text-xs text-muted-foreground"); pct.style.cssText = "width:3em;text-align:right";
    const lines = el("select", "x2-select rounded-lg border border-input bg-secondary px-2 py-1 text-xs");
    lines.style.cssText = "cursor:pointer;min-width:7.5em";
    for (const [v, t] of [[240, "240 lignes"], [480, "480 lignes"]]) { const o = el("option", "", t); o.value = v; lines.append(o); }
    ctl.append(on, force, pct, lines);
    row.append(txt, ctl);
    const sync = () => {
      const ta = envBox(); if (!ta) return;
      const st = parse(ta.value);
      on.checked = st.on; force.value = st.force; pct.textContent = st.force + " %";
      if (![...lines.options].some((o) => +o.value === st.lines)) { const o = el("option", "", st.lines + " lignes"); o.value = st.lines; lines.append(o); }
      const cs = getComputedStyle(ta); lines.style.backgroundColor = cs.backgroundColor; lines.style.color = cs.color; lines.style.borderColor = cs.borderColor;
      lines.value = st.lines; force.disabled = lines.disabled = !st.on; row.style.opacity = "1";
      force.style.opacity = lines.style.opacity = st.on ? "1" : "0.4";
    };
    const apply = () => { const ta = envBox(); if (!ta) return; write(ta, { on: on.checked, force: +force.value, lines: +lines.value }); pct.textContent = force.value + " %"; force.disabled = lines.disabled = !on.checked; force.style.opacity = lines.style.opacity = on.checked ? "1" : "0.4"; };
    on.addEventListener("change", apply);
    force.addEventListener("input", () => { pct.textContent = force.value + " %"; });
    force.addEventListener("change", apply);
    lines.addEventListener("change", apply);
    row.x2sync = sync;
    return row;
  };
  const styleLike = (e, ta) => { const cs = getComputedStyle(ta); e.style.backgroundColor = cs.backgroundColor; e.style.color = cs.color; e.style.borderColor = cs.borderColor; };
  const buildNet = () => {
    const row = el("div", "flex flex-col items-stretch gap-3 px-5 py-3.5");
    row.dataset.x2net = "1";
    const txt = el("div", "min-w-0");
    txt.append(el("div", "text-sm font-medium", "Jeu en ligne (expérimental)"),
      el("div", "mt-0.5 text-xs leading-relaxed text-muted-foreground",
        "Chaque console lance le jeu : l'hôte est le joueur 1, l'invité le joueur 2 (port UDP 7200). " +
        "Pour rejoindre, indiquez l'IP de l'hôte. Délai : 3 images si le ping est sous 40 ms, plus sinon (c'est l'hôte qui décide)."));
    const ctl = el("div", "flex min-w-0 flex-wrap items-center gap-2");
    const lab = (t) => { const e = el("span", "text-xs text-muted-foreground", t); e.style.cssText = "width:4.5em"; return e; };
    const cls = "rounded-lg border border-input bg-secondary px-2 py-1 text-xs";
    const mode = el("select", cls + " x2-select"); mode.style.cssText = "cursor:pointer";
    for (const [v, t] of [["off", "Hors ligne"], ["host", "Héberger (J1)"], ["join", "Rejoindre (J2)"]]) { const o = el("option", "", t); o.value = v; mode.append(o); }
    const peer = el("input", cls + " x2-field"); peer.type = "text"; peer.placeholder = "IP de l'autre console"; peer.spellcheck = false;
    peer.style.cssText = "width:12em";
    const delay = el("select", cls + " x2-select"); delay.style.cssText = "cursor:pointer";
    for (let d = 1; d <= 10; d++) { const o = el("option", "", "délai " + d); o.value = d; delay.append(o); }
    // Mon IP : à donner aux amis ; gardée dans le localStorage (sinon l'IP locale détectée par x2-utf8fix.so)
    const MK = "x2net-monip";
    const local = (window.__x2ips || [])[0] || "";
    const mine = el("input", cls + " x2-field"); mine.type = "text"; mine.spellcheck = false; mine.style.cssText = "width:12em";
    mine.placeholder = local || "votre IP";
    const savedIp = () => { try { return localStorage.getItem(MK) || ""; } catch (e) { return ""; } };
    mine.value = savedIp() || local;
    const copy = el("button", cls + " x2-field", "Copier"); copy.type = "button"; copy.style.cursor = "pointer";
    const hint = el("span", "text-xs text-muted-foreground", local ? "réseau local : " + local : "");
    mine.addEventListener("change", () => { try { localStorage.setItem(MK, mine.value.trim()); } catch (e) {} });
    mine.addEventListener("keydown", (e) => { if (e.key === "Enter") mine.blur(); });
    copy.addEventListener("click", async () => {
      const v = mine.value.trim(); if (!v) return;
      let ok = false;
      try { await navigator.clipboard.writeText(v); ok = true; } catch (e) {}
      if (!ok) { mine.select(); try { ok = document.execCommand("copy"); } catch (e) {} }
      copy.textContent = ok ? "Copiée" : "Copie impossible"; setTimeout(() => { copy.textContent = "Copier"; }, 1500);
    });
    const brk0 = el("div"); brk0.style.cssText = "flex-basis:100%;height:0";
    // Pseudo : commun à tous les jeux (localStorage), envoyé au jeu par X2NET_NAME et montré à l'adversaire
    const PK = "x2net-pseudo";
    const savedPseudo = () => { try { return (localStorage.getItem(PK) || "").replace(/[\r\n"]/g, "").trim().slice(0, 23); } catch (e) { return ""; } };
    const pseudo = el("input", cls + " x2-field"); pseudo.type = "text"; pseudo.placeholder = "votre pseudo"; pseudo.spellcheck = false; pseudo.maxLength = 23;
    pseudo.style.cssText = "width:12em"; pseudo.value = savedPseudo();
    const brkP = el("div"); brkP.style.cssText = "flex-basis:100%;height:0";
    ctl.append(lab("Pseudo"), pseudo, brkP, lab("Mon IP"), mine, copy, hint, brk0, lab("Partie"), mode, peer, delay);
    // Amis : prénom + IP, gardés dans le localStorage du launcher (communs à tous les jeux)
    const FK = "x2net-amis";
    const loadF = () => { try { const a = JSON.parse(localStorage.getItem(FK) || "[]"); return Array.isArray(a) ? a.filter((f) => f && f.name && f.ip) : []; } catch (e) { return []; } };
    const saveF = (a) => { try { localStorage.setItem(FK, JSON.stringify(a)); } catch (e) {} };
    const brk = el("div"); brk.style.cssText = "flex-basis:100%;height:0"; // les amis sur une seconde ligne
    const flab = lab("Amis");
    const fsel = el("select", cls + " x2-select"); fsel.style.cssText = "cursor:pointer;min-width:11em";
    const fname = el("input", cls + " x2-field"); fname.type = "text"; fname.placeholder = "Prénom"; fname.spellcheck = false; fname.style.cssText = "width:8em";
    const btn = (t) => { const b = el("button", cls + " x2-field", t); b.type = "button"; b.style.cursor = "pointer"; return b; };
    const fadd = btn("Enregistrer"), fdel = btn("Supprimer");
    fadd.title = "Garde ce prénom avec l'IP saisie"; fdel.title = "Retire l'ami choisi de la liste";
    ctl.append(brk, flab, fsel, fname, fadd, fdel);
    const fill = () => {
      const a = loadF(), ip = peer.value.trim();
      fsel.textContent = "";
      const o0 = el("option", "", a.length ? "— choisir un ami —" : "— aucun ami —"); o0.value = ""; fsel.append(o0);
      a.forEach((f, i) => { const o = el("option", "", f.name + " (" + f.ip + ")"); o.value = String(i); fsel.append(o); });
      const cur = a.findIndex((f) => f.ip === ip);
      fsel.value = cur >= 0 ? String(cur) : "";
      fdel.disabled = cur < 0; fdel.style.opacity = cur < 0 ? "0.4" : "1";
    };
    const card = el("div"); card.style.cssText = "display:flex;align-items:center;gap:14px;padding:8px 10px;border-radius:10px;background:rgba(0,0,0,.28);border:1px solid rgba(214,168,60,.45)";
    const emb = el("div"); emb.style.cssText = "width:160px;height:60px;flex:none;background-repeat:no-repeat;background-size:640px auto";
    const cinfo = el("div", "min-w-0"); cinfo.style.cssText = "flex:1;min-width:0";
    const cname = el("div", "text-sm font-medium"), crank = el("div", "text-xs"), cbar = el("div"), cfill = el("div"), cstat = el("div", "text-xs text-muted-foreground");
    crank.style.cssText = "color:#f2c94c;font-weight:600";
    cbar.style.cssText = "height:6px;border-radius:3px;background:rgba(255,255,255,.15);margin:5px 0 3px;max-width:22em;overflow:hidden";
    cfill.style.cssText = "height:100%;background:linear-gradient(90deg,#d6a83c,#f7e08a)"; cbar.append(cfill);
    cinfo.append(cname, crank, cbar, cstat); card.append(emb, cinfo);
    const showCard = () => {
      const m = location.hash.match(/^#game:([^:/?]+)/), id = m ? decodeURIComponent(m[1]) : "";
      if (!id || ["ikaruga", "akaikatana", "raiden3", "raiden4", "senjinaleste"].includes(id)) { card.style.display = "none"; return; }
      card.style.display = "flex";
      const d = (window.__x2rank || {})[id] || [0, 0, 0, 0], r = Math.max(0, Math.min(45, d[0] | 0));
      if (window.__x2ranks) { emb.style.backgroundImage = "url(" + window.__x2ranks + ")"; emb.style.backgroundPosition = -(r % 4) * 160 + "px " + -Math.floor(r / 4) * 60 + "px"; }
      cname.textContent = savedPseudo() || "(pas de pseudo)";
      crank.textContent = rkLabel(r) + (r >= 13 ? " · " + RK_NAMES[r] : "");
      cfill.style.width = Math.min(100, Math.round(100 * (d[1] | 0) / rkNeed(r))) + "%";
      cstat.textContent = (d[1] | 0) + " / " + rkNeed(r) + " points · " + (d[2] | 0) + " V · " + (d[3] | 0) + " D" +
        " — en partie : L3 maintenu = j'ai gagné, R3 maintenu = j'ai perdu (compté si les deux joueurs sont d'accord)";
    };
    window.addEventListener("hashchange", showCard);
    row.append(txt, card, ctl);
    const enable = () => { const on = mode.value !== "off"; peer.disabled = delay.disabled = !on; peer.style.opacity = delay.style.opacity = on ? "1" : "0.4"; };
    const sync = () => {
      const ta = envBox(); if (!ta) return;
      const st = nparse(ta.value);
      for (const e of [mode, peer, delay, fsel, fname, fadd, fdel]) styleLike(e, ta);
      if (document.activeElement !== mine) mine.value = savedIp() || local;
      mode.value = st.mode; if (document.activeElement !== peer) peer.value = st.peer; delay.value = Math.min(10, Math.max(1, st.delay)); enable();
      if (document.activeElement !== fsel) fill();
      if (document.activeElement !== pseudo) pseudo.value = savedPseudo();
      styleLike(pseudo, ta);
      showCard();
      if (st.mode !== "off" && st.name !== savedPseudo()) apply(); // pseudo du launcher → réglages de ce jeu
    };
    const apply = () => { const ta = envBox(); if (!ta) return; nwrite(ta, { mode: mode.value, peer: peer.value.trim(), delay: +delay.value, name: savedPseudo() }); enable(); fill(); };
    fsel.addEventListener("change", () => {
      const f = loadF()[+fsel.value]; if (fsel.value === "" || !f) return;
      peer.value = f.ip; fname.value = f.name;
      if (mode.value === "off") mode.value = "join"; // choisir un ami = le rejoindre (l'hôte peut repasser sur « Héberger »)
      apply();
    });
    fadd.addEventListener("click", () => {
      const name = fname.value.trim(), ip = peer.value.trim();
      if (!name || !ip) { (name ? peer : fname).focus(); return; }
      const a = loadF().filter((f) => f.ip !== ip && f.name.toLowerCase() !== name.toLowerCase());
      a.push({ name, ip }); a.sort((x, y) => x.name.localeCompare(y.name, "fr"));
      saveF(a); fill();
    });
    fdel.addEventListener("click", () => {
      const ip = peer.value.trim();
      saveF(loadF().filter((f) => f.ip !== ip)); fname.value = ""; fill();
    });
    fname.addEventListener("keydown", (e) => { if (e.key === "Enter") fadd.click(); });
    pseudo.addEventListener("change", () => { try { localStorage.setItem(PK, pseudo.value.replace(/[\r\n"]/g, "").trim().slice(0, 23)); } catch (e) {} pseudo.value = savedPseudo(); apply(); showCard(); });
    pseudo.addEventListener("keydown", (e) => { if (e.key === "Enter") pseudo.blur(); });
    mode.addEventListener("change", apply);
    delay.addEventListener("change", apply);
    peer.addEventListener("change", apply);
    peer.addEventListener("keydown", (e) => { if (e.key === "Enter") peer.blur(); });
    row.x2sync = sync;
    return row;
  };
  // Effets vidéo (X2VID_*, lus par x2-player) : bombé, scanlines, masque, vignette, halo, pixels nets, luminosité, saturation
  const VRX = /^\s*X2VID_[A-Z]+\s*=/;
  const VIDS = [["CURVE", "Écran bombé", 0], ["SCAN", "Scanlines", 0], ["MASK", "Masque de phosphore", 0], ["VIGN", "Vignette", 0],
    ["BLOOM", "Halo lumineux", 0], ["SHARP", "Pixels nets", 0], ["BRIGHT", "Luminosité", 50], ["SAT", "Saturation", 50], ["SIDE", "Bords flous (écran large)", 0]];
  const VSEL = [["SCALE", "Mise à l'échelle", [["0", "Ajustée à la fenêtre"], ["1", "Pixels entiers"]]],
    ["ASPECT", "Format de l'image", [["0", "Original du jeu"], ["1", "4:3"], ["2", "16:9"], ["3", "Étiré (plein écran)"]]]];
  const VPRE = { "Aucun": {}, "CRT léger": { SCAN: 30, MASK: 15, VIGN: 20, BLOOM: 15 }, "CRT arcade": { CURVE: 35, SCAN: 55, MASK: 30, VIGN: 40, BLOOM: 30, SHARP: 40, BRIGHT: 58, SAT: 58 },
    "Vieux téléviseur": { CURVE: 70, SCAN: 60, MASK: 40, VIGN: 60, BLOOM: 45, BRIGHT: 60, SAT: 45 }, "Pixels nets": { SHARP: 70 } };
  const vparse = (t) => { const o = {}; for (const [k, , d] of VIDS) { const m = t.match(new RegExp("^\\s*X2VID_" + k + "\\s*=\\s*(\\d+)", "m")); o[k] = m ? Math.min(100, +m[1]) : d; } for (const [k] of VSEL) { const m = t.match(new RegExp("^\\s*X2VID_" + k + "\\s*=\\s*(\\d+)", "m")); o[k] = m ? m[1] : "0"; } return o; };
  const vwrite = (ta, o) => setEnv(ta, VRX, [...VIDS.filter(([k, , d]) => o[k] !== d).map(([k]) => "X2VID_" + k + "=" + o[k]), ...VSEL.filter(([k]) => o[k] && o[k] !== "0").map(([k]) => "X2VID_" + k + "=" + o[k])]);
  const buildVid = () => {
    const row = el("div", "flex flex-col items-stretch gap-3 px-5 py-3.5");
    row.dataset.x2vid = "1";
    const txt = el("div", "min-w-0");
    txt.append(el("div", "text-sm font-medium", "Effets vidéo (CRT)"),
      el("div", "mt-0.5 text-xs leading-relaxed text-muted-foreground",
        "Écran bombé, scanlines, masque de phosphore, vignette, halo, pixels nets, luminosité et saturation, appliqués à l'image du jeu (rendu Vulkan). Pris en compte au prochain lancement."));
    const cls = "rounded-lg border border-input bg-secondary px-2 py-1 text-xs";
    const pre = el("select", cls + " x2-select"); pre.style.cssText = "cursor:pointer";
    for (const n of ["Personnalisé", ...Object.keys(VPRE)]) { const o = el("option", "", n); o.value = n; pre.append(o); }
    const grid = el("div"); grid.style.cssText = "display:grid;grid-template-columns:repeat(auto-fill,minmax(15em,1fr));gap:.5rem 1.5rem";
    const sl = {};
    const collect = () => { const o = {}; for (const [kk] of VIDS) o[kk] = +sl[kk].r.value; for (const [kk] of VSEL) o[kk] = sels[kk].value; return o; };
    for (const [k, lab] of VIDS) {
      const w = el("label", "text-xs text-muted-foreground"); w.style.cssText = "display:flex;align-items:center;gap:.5rem";
      const n = el("span", "", lab); n.style.cssText = "width:9.5em;flex:none";
      const r = el("input"); r.type = "range"; r.min = 0; r.max = 100; r.step = 5; r.style.cssText = "flex:1;min-width:0;accent-color:var(--primary)";
      const v = el("span", "", ""); v.style.cssText = "width:2.6em;text-align:right";
      w.append(n, r, v); grid.append(w); sl[k] = { r, v };
      r.addEventListener("input", () => { v.textContent = r.value; });
      r.addEventListener("change", () => { const ta = envBox(); if (!ta) return; vwrite(ta, collect()); });
    }
    const sels = {}; const selrow = el("div"); selrow.style.cssText = "display:flex;flex-wrap:wrap;align-items:center;gap:.5rem 1.5rem";
    selrow.append(pre);
    for (const [k, lab, opts] of VSEL) {
      const w = el("label", "text-xs text-muted-foreground"); w.style.cssText = "display:flex;align-items:center;gap:.5rem";
      const s2 = el("select", cls + " x2-select"); s2.style.cssText = "cursor:pointer";
      for (const [v, n] of opts) { const o = el("option", "", n); o.value = v; s2.append(o); }
      w.append(el("span", "", lab), s2); selrow.append(w); sels[k] = s2;
      s2.addEventListener("change", () => { const ta = envBox(); if (!ta) return; vwrite(ta, collect()); });
    }
    row.append(txt, selrow, grid);
    pre.addEventListener("change", () => {
      const ta = envBox(); if (!ta || pre.value === "Personnalisé") return;
      const p = VPRE[pre.value], o = collect(); for (const [k, , d] of VIDS) o[k] = p[k] != null ? p[k] : d; vwrite(ta, o);
    });
    row.x2sync = () => {
      const ta = envBox(); if (!ta) return; const o = vparse(ta.value);
      for (const [k] of VIDS) { sl[k].r.value = o[k]; sl[k].v.textContent = o[k]; }
      for (const [k] of VSEL) { sels[k].value = o[k]; styleLike(sels[k], ta); }
      styleLike(pre, ta);
      pre.value = Object.keys(VPRE).find((n) => VIDS.filter(([k]) => k !== "SIDE").every(([k, , d]) => (VPRE[n][k] != null ? VPRE[n][k] : d) === o[k])) || "Personnalisé";
    };
    return row;
  };
  const place = () => {
    const ta = envBox();
    let row = document.querySelector("[data-x2sl]");
    if (!ta) { if (row) row.remove(); for (const q of ["[data-x2net]", "[data-x2vid]"]) { const n = document.querySelector(q); if (n) n.remove(); } return; }
    if (!row) {
      row = build();
      // section « Affichage » / « Display » si elle existe, sinon juste avant le champ Environnement
      const title = [...document.querySelectorAll("div,h1,h2,h3,h4,span")].find((e) => e.children.length === 0 && /^(affichage|display)$/i.test(e.textContent.trim()));
      const card = title && title.closest(".surface");
      if (card) {
        const rows = card.querySelectorAll(".sm\\:justify-between");
        const last = rows[rows.length - 1];
        if (last) last.after(row); else card.append(row);
      } else ta.parentElement.before(row);
    }
    let vid = document.querySelector("[data-x2vid]");
    if (!vid) { vid = buildVid(); row.after(vid); }
    let net = document.querySelector("[data-x2net]");
    if (!net) { net = buildNet(); vid.after(net); }
    if (document.activeElement !== ta) { row.x2sync(); vid.x2sync(); net.x2sync(); }
  };
  let pending = false;
  new MutationObserver(() => { if (!pending) { pending = true; requestAnimationFrame(() => { pending = false; place(); }); } })
    .observe(document.documentElement, { childList: true, subtree: true });
  document.addEventListener("input", (e) => { if (e.target === envBox()) { for (const r of document.querySelectorAll("[data-x2sl],[data-x2vid],[data-x2net]")) r.x2sync(); } }, true);
  place();
})();
// Section « Commandes » renommée « Configuration Steam Deck », et sous-section « Manette ou stick USB » :
// schéma cliquable d'un stick (8 ou 6 boutons) ou d'une manette, qui suit l'appareil branché.
// Écrit X2FIX_STICK (stick), X2FIX_GAMEPAD (manette), X2FIX_STICK_PANEL, X2FIX_STICK_PLAYER (lus par x2-utf8fix.so).
(() => {
  if (window.__x2stick) return;
  window.__x2stick = true;
  const NS = "http://www.w3.org/2000/svg";
  const TITLE_RX = /^(commandes|controls|configuration steam deck)$/i;
  const SRX = /^\s*X2FIX_(STICK|STICK_PANEL|STICK_P1|STICK_PLAYER|GAMEPAD)\s*=/;
  const envBox = () => document.querySelector('textarea[placeholder="X2_TOUCH=0"]');
  const PANELS = {
    xbox: { label: "Stick 8 boutons (X Y RB LB / A B RT LT)", art: "stick", keys: ["west", "north", "r1", "l1", "south", "east", "r2", "l2"] },
    lb: { label: "Stick 8 boutons, LB à gauche", art: "stick", keys: ["l1", "west", "north", "r1", "l2", "south", "east", "r2"] },
    six: { label: "Stick 6 boutons (3 + 3)", art: "stick", keys: ["west", "north", "r1", "south", "east", "r2"] },
    pad: { label: "Manette (Xbox, PlayStation…)", art: "pad", keys: ["l2", "r2", "l1", "r1", "north", "west", "east", "south"] },
  };
  const PHYS = { south: "A", east: "B", west: "X", north: "Y", l1: "LB", r1: "RB", l2: "LT", r2: "RT" };
  const GP_INDEX = { south: 0, east: 1, west: 2, north: 3, l1: 4, r1: 5, l2: 6, r2: 7 };
  // familles de jeux (comme padmap.c du runtime) : les lettres a-d sont les boutons A-D de KOF (borne 1 4 2 5),
  // les chiffres 1-6 les boutons de la borne. Chaque famille a ses noms, ses couleurs et ses dispositions.
  const ABCD = { a: "#e5484d", b: "#f5b400", c: "#2fb36b", d: "#3b82f6" };
  const FAMS = {
    kof: { names: { a: "A", b: "B", c: "C", d: "D" }, colors: ABCD, letters: true,
      choices: ["", "a", "b", "c", "d", "ab", "cd", "bc", "abc", "bcd", "abcd", "s"],
      d8: { west: "a", north: "c", r1: "cd", l1: "abc", south: "b", east: "d", r2: "ab", l2: "bcd" },
      d6: { west: "a", north: "c", r1: "cd", l1: "", south: "b", east: "d", r2: "ab", l2: "" },
      dpad: { west: "a", south: "b", north: "c", east: "d", r2: "ab", r1: "cd", l2: "abc", l1: "bcd" },
      legend: "A poing faible · B pied faible · C poing fort · D pied fort" },
    sf: { names: { 1: "LP", 2: "MP", 3: "HP", 4: "LK", 5: "MK", 6: "HK" },
      colors: { 1: "#3b82f6", 2: "#f5b400", 3: "#e5484d", 4: "#22b8cf", 5: "#2fb36b", 6: "#a855f7" },
      choices: ["", "1", "2", "3", "4", "5", "6", "14", "25", "36", "123", "456", "s"],
      d8: { west: "1", north: "2", r1: "3", l1: "123", south: "4", east: "5", r2: "6", l2: "456" },
      d6: { west: "1", north: "2", r1: "3", l1: "", south: "4", east: "5", r2: "6", l2: "" },
      dpad: { west: "1", north: "2", r1: "3", south: "4", east: "5", r2: "6", l1: "123", l2: "456" },
      legend: "LP MP HP poings faible, moyen, fort · LK MK HK pieds faible, moyen, fort" },
    bb: { names: { 1: "A", 2: "B", 3: "C", 4: "D" }, colors: { 1: ABCD.a, 2: ABCD.b, 3: ABCD.c, 4: ABCD.d },
      choices: ["", "1", "2", "3", "4", "12", "23", "123", "1234", "s"],
      d8: { west: "1", north: "2", r1: "3", l1: "123", south: "4", east: "23", r2: "12", l2: "1234" },
      d6: { west: "1", north: "2", r1: "3", l1: "", south: "4", east: "23", r2: "12", l2: "" },
      dpad: { west: "1", north: "2", r1: "3", south: "4", east: "23", r2: "12", l1: "123", l2: "1234" },
      legend: "A faible · B moyen · C fort · D Drive (A+B barrière, B+C projection)" },
    shmup: { names: { 1: "TIR", 2: "POL", 3: "LIB" }, colors: { 1: "#e5484d", 2: "#3b82f6", 3: "#f5b400" },
      choices: ["", "1", "2", "3", "12", "s"],
      d8: { west: "1", north: "2", r1: "3", l1: "", south: "1", east: "2", r2: "3", l2: "" },
      d6: { west: "1", north: "2", r1: "3", l1: "", south: "1", east: "2", r2: "3", l2: "" },
      dpad: { south: "1", east: "2", west: "3", north: "3", r1: "2", l1: "3", r2: "1", l2: "" },
      legend: "TIR tir · POL changement de polarité · LIB libération de l'énergie absorbée" },
  };
  FAMS.gok = { ...FAMS.kof, names: { a: "LP", b: "LK", c: "HP", d: "HK" }, legend: "LP poing faible · LK pied faible · HP poing fort · HK pied fort" };
  const FAM_OF = { hsf2: "sf", vsav: "sf", sfiii3: "sf", sfz3: "sf", ssf4ae: "sf", bbcs: "bb", bbct: "bb", sse: "bb", chaosbreaker: "bb", goketsuji: "gok", ikaruga: "shmup" };
  const gameId = () => { const m = location.hash.match(/^#game:([^:/?]+)/); return m ? decodeURIComponent(m[1]) : ""; };
  let famId = "", FAM = FAMS.kof, DEFAULT, DEFAULT6, DEFAULTPAD, COLORS, CHOICES;
  const useFam = () => { // vrai si la famille a changé (autre jeu affiché)
    const id = FAM_OF[gameId()] || "kof";
    if (id === famId) return false;
    famId = id; FAM = FAMS[id];
    DEFAULT = FAM.d8; DEFAULT6 = FAM.d6; DEFAULTPAD = FAM.dpad; CHOICES = FAM.choices;
    COLORS = { ...FAM.colors, s: "#9ca3af" };
    return true;
  };
  useFam();
  const label = (k) => (!k ? "—" : k === "s" ? "START" : k.split("").map((c) => FAM.names[c.toLowerCase()] || c.toUpperCase()).join("+"));
  const PADS = window.__x2pads || [];
  const KIND = { stick8: "stick 8 boutons", stick6: "stick 6 boutons", pad: "manette" };
  const STICK_RX = /stick|arcade|fight|real arcade|\brap\b|vlx|panthera|qanba|victrix|hit ?box|brook|astro city|egret|neo ?geo|x-arcade|xin-?mo|i-?pac|ultimarc|zero delay|obsidian/i;
  const isDeckId = (id) => /28de|steam|valve|deck|x-box 360 pad \d/i.test(id);
  const kindOf = (name) => (!STICK_RX.test(name) ? "pad" : /virtua stick/i.test(name) ? "stick6" : "stick8");
  const panelOf = (kind) => (kind === "pad" ? "pad" : kind === "stick6" ? "six" : "xbox");

  const parseMap = (str, base) => {
    const map = { ...base };
    for (const part of str.split(",")) { const [k, v] = part.split("="); if (k && k.trim() in PHYS) map[k.trim()] = (v || "").trim().replace(/^-$/, ""); }
    // réglage d'un autre type de jeu (lettres pour un jeu à chiffres, ou l'inverse) : disposition du jeu
    for (const k in map) if (map[k] && map[k] !== "s" && (FAM.letters ? /[1-6]/ : /[a-d]/i).test(map[k])) map[k] = base[k] || "";
    return map;
  };
  const parse = (t) => {
    const m = t.match(/^\s*X2FIX_STICK\s*=(.*)$/m), g = t.match(/^\s*X2FIX_GAMEPAD\s*=(.*)$/m), p = t.match(/^\s*X2FIX_STICK_PANEL\s*=\s*(\w+)/m);
    return {
      on: !!(m || g),
      map: m ? parseMap(m[1], DEFAULT) : { ...DEFAULT },
      pmap: g ? parseMap(g[1], DEFAULTPAD) : { ...DEFAULTPAD },
      panel: p && (PANELS[p[1]] || p[1] === "auto") ? p[1] : "auto",
      player: /^\s*X2FIX_STICK_PLAYER\s*=\s*2/m.test(t) || /^\s*X2FIX_STICK_P1\s*=\s*0/m.test(t) ? 2 : 1,
    };
  };
  const ser = (map) => Object.keys(PHYS).map((k) => k + "=" + (map[k] || "-")).join(",");
  const write = (ta, st) => {
    const keep = ta.value.split("\n").filter((x) => !SRX.test(x));
    while (keep.length && !keep[keep.length - 1].trim()) keep.pop();
    if (st.on) keep.push("X2FIX_STICK=" + ser(st.map), "X2FIX_GAMEPAD=" + ser(st.pmap));
    if (st.panel !== "auto") keep.push("X2FIX_STICK_PANEL=" + st.panel);
    if (st.player === 2) keep.push("X2FIX_STICK_PLAYER=2");
    Object.getOwnPropertyDescriptor(HTMLTextAreaElement.prototype, "value").set.call(ta, keep.join("\n"));
    ta.dispatchEvent(new Event("input", { bubbles: true }));
    setTimeout(() => { ta.focus({ preventScroll: true }); ta.blur(); }, 30);
  };

  const svg = (tag, attrs, parent) => { const e = document.createElementNS(NS, tag); for (const k in attrs) e.setAttribute(k, attrs[k]); if (parent) parent.append(e); return e; };
  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt) e.textContent = txt; return e; };
  const slice = (cx, cy, r, a0, a1) => {
    const p = (a) => [cx + r * Math.cos(a), cy + r * Math.sin(a)];
    const [x0, y0] = p(a0), [x1, y1] = p(a1);
    return `M${cx},${cy} L${x0},${y0} A${r},${r} 0 ${a1 - a0 > Math.PI ? 1 : 0} 1 ${x1},${y1} Z`;
  };

  // positions des boutons : [x, y, rayon] dans l'ordre de PANELS[..].keys
  const POS = {
    xbox: [[262, 96, 27], [330, 80, 27], [400, 80, 27], [468, 90, 27], [254, 172, 27], [322, 156, 27], [392, 156, 27], [460, 166, 27]],
    lb: [[262, 96, 27], [330, 80, 27], [400, 80, 27], [468, 90, 27], [254, 172, 27], [322, 156, 27], [392, 156, 27], [460, 166, 27]],
    six: [[290, 96, 27], [364, 80, 27], [440, 88, 27], [282, 172, 27], [356, 156, 27], [432, 164, 27]],
    pad: [[205, 30, 15], [395, 30, 15], [212, 63, 15], [388, 63, 15], [380, 101, 15], [352, 129, 15], [408, 129, 15], [380, 157, 15]],
  };
  // panneaux dessinés des thèmes (images lues à côté de x2-utf8fix.so, passées en data: URL), pour les sticks
  // 8 et 6 boutons. Coordonnées mesurées sur l'image (src = largeur d'origine), ramenées à 600 de large.
  //  - Astro City : gabarit Mad Catz SE (trous transparents) ; 6 boutons = 2 trous de droite effacés
  //  - Egret II : photo de l'Egret II Mini (6 boutons, boule effacée) ; 8 boutons = panneau élargi au centre (4e colonne à gauche)
  const skin = (img, src, h, pos, lever, ball) => {
    const k = 600 / src;
    return { img, h: h * k, pos: pos.map(([x, y, r]) => [x * k, y * k, r * k]), lever: [lever[0] * k, lever[1] * k], ball: ball * k };
  };
  const ASTRO8 = [[532, 290, 46], [667, 238, 46], [815, 241, 46], [963, 248, 46], [500, 445, 46], [638, 394, 46], [783, 396, 46], [930, 399, 46]];
  const EGRET8 = [[532, 152, 51], [650, 108, 51], [768, 108, 51], [886, 108, 51], [514, 282, 51], [632, 238, 51], [750, 238, 51], [868, 238, 51]]; // grille régulière (boutons de la photo effacés)
  const EGRET6 = [[520, 163, 51], [634, 119, 51], [758, 136, 51], [496, 298, 51], [610, 250, 51], [734, 270, 51]]; // photo d'origine
  const six = (p) => [p[0], p[1], p[2], p[4], p[5], p[6]];
  const SKINS = {
    astro: { eight: skin(window.__x2astro, 1084, 737, ASTRO8, [264, 326], 46), six: skin(window.__x2astro6, 1084, 737, six(ASTRO8), [264, 326], 46),
      capDy: 10, capFill: "#9097ad", plaque: true, ballGrad: "x2stBall", gate: true },
    egret: { eight: skin(window.__x2egret, 1006, 420, EGRET8, [210, 198], 58), six: skin(window.__x2egret6, 890, 420, EGRET6, [210, 198], 58),
      capDy: 12, capFill: "#f4f4f8", plaque: false, ballGrad: "x2stBallV", gate: false },
  };
  // Taito Vewlix : panneau dessiné en vectoriel, un coloris par thème. Gabarit 1P : bandeau à vis, filets,
  // trame de points en bas, stick à gauche, 8 boutons (colonne de gauche abaissée), START à droite.
  const VEW8 = [[292, 112, 26], [352, 88, 26], [414, 88, 26], [476, 88, 26], [282, 182, 26], [342, 158, 26], [404, 158, 26], [466, 158, 26]];
  const VEWC = {
    blue: { base: "#177dca", deep: "#130e73", stripe: "#0f63ad", ring: "#96999b", dots: "#1d2a7a", logo: "#c4c8d6", ls: "#130e73" },
    black: { base: "#0c0c0d", deep: "#000000", stripe: "#202023", ring: "#8f9095", dots: null, logo: "#8a8a90", ls: "#000000" },
    red: { base: "#d8100a", deep: "#141010", stripe: "#b20c07", ring: "#9a9a9e", dots: "#2d1212", logo: "#e6e6ea", ls: "#141010" },
    yellow: { base: "#fbb105", deep: "#141210", stripe: "#d99904", ring: "#9a9a9e", dots: "#3a2e22", logo: "#22205a", ls: "#f4f4f8" },
    grey: { base: "#5d5c60", deep: "#18181a", stripe: "#4b4a4e", ring: "#a4a5aa", dots: "#3a3a3d", logo: "#d4d4d8", ls: "#18181a" },
  };
  for (const [k, c] of Object.entries(VEWC)) SKINS["vewlix-" + k] = { vec: c, capDy: 12, capFill: "#f4f4f8", gate: false,
    eight: { h: 240, pos: VEW8, lever: [120, 140], ball: 24 }, six: { h: 240, pos: six(VEW8), lever: [120, 140], ball: 24 } };
  // SNK Neo Geo MVS : panneau rouge à rayures blanches en diagonale, bandeau noir « LEFT PLAYER START »,
  // 2 rangées de 4 boutons (colonne de gauche abaissée), logo NEO·GEO MVS au centre. Dessiné en vectoriel.
  const NEO8 = [[276, 142, 24], [332, 123, 24], [390, 123, 24], [448, 123, 24], [262, 204, 24], [318, 185, 24], [376, 185, 24], [434, 185, 24]];
  SKINS.neogeo = { vec: { neo: true }, capDy: 12, capFill: "#ffffff", gate: false,
    eight: { h: 262, pos: NEO8, lever: [116, 170], ball: 25 }, six: { h: 262, pos: six(NEO8), lever: [116, 170], ball: 25 } };
  // Capcom Street Fighter II (Champion Edition) : granit gris, disque noir du stick à étoile jaune et mouvements,
  // bloc noir des boutons PUNCH (JAB STRONG FIERCE) / KICK (SHORT FORWARD ROUNDHOUSE), logo CAPCOM.
  const SF8 = [[254, 158, 27], [322, 158, 27], [390, 158, 27], [458, 158, 27], [254, 228, 27], [322, 228, 27], [390, 228, 27], [458, 228, 27]];
  SKINS.sf2 = { vec: { sf2: true }, capDy: 9, capFill: "#ffffff", gate: false,
    eight: { h: 306, pos: SF8, lever: [112, 196], ball: 24 }, six: { h: 306, pos: six(SF8), lever: [112, 196], ball: 24 } };
  // Sega Naomi Universal Cabinet : cadre orange, dégradé noir → orange → jaune, anneaux lumineux de « stade »,
  // logo SEGA et 1PLAY, logo NAOMI UNIVERSAL CABINET. Pas de trous imprimés : boutons en arc à la Sega.
  const NAO8 = [[272, 132, 25], [332, 113, 25], [394, 113, 25], [456, 118, 25], [262, 194, 25], [322, 175, 25], [384, 175, 25], [446, 180, 25]];
  SKINS.naomi = { vec: { naomi: true }, capDy: 12, capFill: "#ffffff", gate: false,
    eight: { h: 250, pos: NAO8, lever: [116, 168], ball: 25 }, six: { h: 250, pos: six(NAO8), lever: [116, 168], ball: 25 } };
  // Sega Blast City : nuit noire puis traînées violettes, magenta, rouges et orange, éclat blanc, logo SEGA,
  // flèche chromée rouge « 1 », 1PLAY, logo chromé BLAST CITY. Boutons en arc à la Sega (comme la Naomi).
  SKINS.blast = { vec: { blast: true }, capDy: 12, capFill: "#ffffff", gate: false,
    eight: { h: 250, pos: NAO8, lever: [116, 168], ball: 25 }, six: { h: 250, pos: six(NAO8), lever: [116, 168], ball: 25 } };
  // légendes de la manette : [x, y, ancrage]
  const CAP_PAD = [[184, 34, "end"], [416, 34, "start"], [191, 67, "end"], [409, 67, "start"], [399, 98, "start"], [343, 160, "middle"], [417, 160, "middle"], [380, 185, "middle"]];

  const build = () => {
    const box = el("div", "px-5 py-4");
    box.dataset.x2stick = "1";
    box.style.borderTop = "1px solid color-mix(in oklab, currentColor 12%, transparent)";
    const head = el("div", "flex flex-wrap items-center justify-between gap-3");
    const ht = el("div", "min-w-0");
    const h = el("div", "font-display text-xs font-semibold uppercase tracking-[0.2em] text-amber", "Manette ou stick USB");
    const hd = el("div", "mt-1 text-xs leading-relaxed text-muted-foreground",
      "Toute manette branchée en USB est reconnue (plus de 750 modèles) et prend automatiquement une disposition adaptée : stick 8 ou 6 boutons, ou manette. Le schéma suit l'appareil branché. Cochez « Personnaliser » puis touchez un bouton du schéma pour le changer.");
    const det = el("div", "mt-1.5 flex flex-wrap gap-1.5");
    ht.append(h, hd, det);
    const ctl = el("div", "flex flex-wrap items-center gap-2");
    const onLbl = el("label", "flex cursor-pointer items-center gap-2 text-xs");
    const on = el("input"); on.type = "checkbox"; on.style.cssText = "width:18px;height:18px;accent-color:var(--primary);cursor:pointer";
    onLbl.append(on, el("span", "", "Personnaliser"));
    const sel = (opts) => { const e = el("select", "x2-select rounded-lg border border-input bg-secondary px-2 py-1 text-xs"); e.style.cssText = "cursor:pointer"; for (const [v, t] of opts) { const o = el("option", "", t); o.value = v; e.append(o); } return e; };
    const player = sel([[1, "Manette USB : joueur 1"], [2, "Manette USB : joueur 2"]]);
    player.title = "Avec une seule manette USB, le Deck prend l'autre joueur. Avec deux, elles sont joueurs 1 et 2.";
    const panel = sel([["auto", "Schéma : automatique"], ...Object.entries(PANELS).map(([k, p]) => [k, p.label])]);
    const reset = el("button", "rounded-lg border border-input bg-secondary px-2.5 py-1 text-xs hover:opacity-80", "Par défaut");
    ctl.append(onLbl, player, panel, reset);
    head.append(ht, ctl);

    const W = 600, H = 250;
    const s = svg("svg", { viewBox: `0 0 ${W} ${H}`, role: "img" });
    s.style.cssText = "display:block;width:100%;max-width:640px;margin:14px auto 4px;user-select:none";
    const defs = svg("defs", {}, s);
    const grad = (id, stops, attrs, tag = "linearGradient") => { const g = svg(tag, { id, ...attrs }, defs); for (const [o, c, op] of stops) svg("stop", { offset: o, "stop-color": c, ...(op != null ? { "stop-opacity": op } : {}) }, g); };
    grad("x2stPanel", [["0", "#262a3b"], ["1", "#12141d"]], { x1: 0, y1: 0, x2: 0, y2: 1 });
    grad("x2stBody", [["0", "#3a3f52"], ["0.55", "#242838"], ["1", "#15171f"]], { x1: 0, y1: 0, x2: 0, y2: 1 });
    grad("x2stBall", [["0", "#ff8a8a"], [".45", "#e5484d"], ["1", "#7a1418"]], { cx: ".35", cy: ".3", r: ".75" }, "radialGradient");
    grad("x2stBallV", [["0", "#aab0ee"], [".5", "#626ab2"], ["1", "#2f3470"]], { cx: ".38", cy: ".32", r: ".75" }, "radialGradient"); // boule de l'Egret II
    grad("x2stBallW", [["0", "#ffffff"], [".55", "#e4e6eb"], ["1", "#959aa5"]], { cx: ".36", cy: ".3", r: ".75" }, "radialGradient"); // boule du Vewlix
    grad("x2stBallK", [["0", "#6b6b72"], [".5", "#1c1c20"], ["1", "#000000"]], { cx: ".36", cy: ".3", r: ".75" }, "radialGradient"); // boule du Neo Geo MVS
    grad("x2stShine", [["0", "#fff", ".55"], ["1", "#fff", "0"]], { cx: ".5", cy: ".25", r: ".6" }, "radialGradient");
    const glow = svg("filter", { id: "x2stGlow", x: "-50%", y: "-50%", width: "200%", height: "200%" }, defs);
    svg("feGaussianBlur", { stdDeviation: "6", result: "b" }, glow);
    const mg = svg("feMerge", {}, glow); svg("feMergeNode", { in: "b" }, mg); svg("feMergeNode", { in: "SourceGraphic" }, mg);
    const shadow = svg("filter", { id: "x2stShadow", x: "-20%", y: "-20%", width: "140%", height: "150%" }, defs);
    svg("feDropShadow", { dx: "0", dy: "3", stdDeviation: "2.5", "flood-color": "#000", "flood-opacity": ".55" }, shadow);
    const art = svg("g", {}, s), btnLayer = svg("g", {}, s);
    let lever = null, artKind = "";

    const drawStick = () => {
      svg("rect", { x: 6, y: 6, width: W - 12, height: H - 12, rx: 26, fill: "url(#x2stPanel)", stroke: "#3a3f55", "stroke-width": 1.5 }, art);
      svg("rect", { x: 14, y: 14, width: W - 28, height: H - 28, rx: 20, fill: "none", stroke: "#ffffff", "stroke-opacity": ".05" }, art);
      for (const [x, y] of [[26, 26], [W - 26, 26], [26, H - 26], [W - 26, H - 26]]) svg("circle", { cx: x, cy: y, r: 3.2, fill: "#555b73" }, art);
      const jx = 118, jy = 132;
      svg("circle", { cx: jx, cy: jy, r: 50, fill: "#0b0c12", stroke: "#33384b", "stroke-width": 2 }, art);
      svg("circle", { cx: jx, cy: jy, r: 34, fill: "none", stroke: "#2a2e3e", "stroke-width": 1, "stroke-dasharray": "3 5" }, art);
      lever = svg("g", { style: "transition:transform .08s" }, art);
      svg("rect", { x: jx - 5, y: jy - 42, width: 10, height: 44, rx: 4, fill: "#9aa0b4" }, lever);
      svg("circle", { cx: jx, cy: jy - 46, r: 27, fill: "url(#x2stBall)", filter: "url(#x2stShadow)" }, lever);
      svg("ellipse", { cx: jx - 7, cy: jy - 56, rx: 11, ry: 7, fill: "#fff", "fill-opacity": ".35" }, lever);
      const t = svg("text", { x: jx, y: H - 24, "text-anchor": "middle", "font-size": 11, fill: "#7d8399", "letter-spacing": "2" }, art); t.textContent = "JOYSTICK";
      const st = svg("text", { x: 470, y: 36, "text-anchor": "end", "font-size": 10, fill: "#6b7088", "letter-spacing": "2" }, art); st.textContent = "START";
      svg("rect", { x: 480, y: 26, width: 30, height: 13, rx: 6.5, fill: "#2b2f40", stroke: "#444a61" }, art);
    };
    const drawPad = () => {
      // proportions d'une manette type Xbox : gâchettes et tranches derrière le corps, poignées
      for (const x of [205, 395]) svg("rect", { x: x - 30, y: 14, width: 60, height: 34, rx: 13, fill: "#1b1e2a", stroke: "#3a3f55" }, art);
      for (const [x, d] of [[212, 1], [388, -1]]) svg("path", { d: `M${x - 46 * d},74 Q${x - 44 * d},52 ${x},52 Q${x + 44 * d},52 ${x + 50 * d},70 L${x + 46 * d},78 L${x - 42 * d},80 Z`, fill: "#22252f", stroke: "#3a3f55" }, art);
      svg("path", { d: "M215,80 C245,72 355,72 385,80 C415,87 433,101 441,127 C454,168 466,226 459,255 C452,281 425,284 410,265 C397,248 386,234 369,228 C343,220 257,220 231,228 C214,234 203,248 190,265 C175,284 148,281 141,255 C134,226 146,168 159,127 C167,101 185,87 215,80 Z",
        fill: "url(#x2stBody)", stroke: "#4a5068", "stroke-width": 1.5, filter: "url(#x2stShadow)" }, art);
      svg("path", { d: "M222,88 C252,81 348,81 378,88", fill: "none", stroke: "#fff", "stroke-opacity": ".09", "stroke-width": 3, "stroke-linecap": "round" }, art);
      // stick gauche (haut), croix et stick droit (bas), comme sur une manette Xbox
      for (const [x, y, r] of [[222, 129, 23], [346, 184, 21]]) {
        svg("circle", { cx: x, cy: y, r: r + 4, fill: "#0b0c12", stroke: "#33384b", "stroke-width": 1.5 }, art);
        svg("circle", { cx: x, cy: y, r: r - 6, fill: "#2a2e3e", stroke: "#4a5068" }, art);
      }
      lever = svg("g", { style: "transition:transform .08s" }, art);
      svg("circle", { cx: 222, cy: 129, r: 17, fill: "#3a3f52", stroke: "#5a607a" }, lever);
      svg("circle", { cx: 222, cy: 129, r: 11, fill: "none", stroke: "#000", "stroke-opacity": ".25" }, lever);
      svg("circle", { cx: 254, cy: 184, r: 25, fill: "#0b0c12", stroke: "#33384b", "stroke-width": 1.5 }, art);
      svg("path", { d: "M245,166 h18 v9 h9 v18 h-9 v9 h-18 v-9 h-9 v-18 h9 Z", fill: "#2a2e3e", stroke: "#4a5068" }, art);
      svg("circle", { cx: 380, cy: 129, r: 46, fill: "#000", "fill-opacity": ".18" }, art); // cuvette des boutons
      for (const [x, t] of [[276, "BACK"], [324, "START"]]) {
        svg("rect", { x: x - 9, y: 124, width: 18, height: 10, rx: 5, fill: "#2b2f40", stroke: "#444a61" }, art);
        const tx = svg("text", { x, y: 147, "text-anchor": "middle", "font-size": 7.5, fill: "#6b7088", "letter-spacing": "1" }, art); tx.textContent = t;
      }
      svg("circle", { cx: 300, cy: 101, r: 11, fill: "#2b2f40", stroke: "#f59e0b", "stroke-opacity": ".55", "stroke-width": 1.5 }, art);
      svg("circle", { cx: 300, cy: 101, r: 5, fill: "#f59e0b", "fill-opacity": ".35" }, art);
    };
    const drawVewlix = (c, p) => {
      const h = p.h, [jx, jy] = p.lever, X2 = W - 2;
      svg("rect", { x: 2, y: 2, width: W - 4, height: h - 4, rx: 5, fill: c.base, stroke: "#000", "stroke-opacity": ".55", "stroke-width": 1.5 }, art);
      for (let y = 30, i = 0; y < h - 6; y += 9, i++) { const bold = i % 4 === 1; // filets horizontaux
        svg("line", { x1: 3, x2: X2 - 1, y1: y, y2: y, stroke: bold ? c.deep : c.stripe, "stroke-width": bold ? 1.4 : 0.8, "stroke-opacity": bold ? ".75" : ".7" }, art); }
      if (c.dots) for (let r = 0; r < 10; r++) { const y = h - 6 - r * 5, rad = 2.1 * (1 - r / 10); // trame de points, dense en bas
        for (let x = 5 + (r % 2) * 2.5; x < X2 - 3; x += 5) svg("circle", { cx: x, cy: y, r: rad, fill: c.dots, "fill-opacity": ".85" }, art); }
      svg("rect", { x: 3, y: 10, width: W - 6, height: 7, fill: c.deep }, art); // bandeau du haut
      for (const x of [13, 205, 395, 587]) { svg("circle", { cx: x, cy: 13.5, r: 5.5, fill: c.deep }, art); svg("circle", { cx: x, cy: h - 13, r: 5, fill: c.deep }, art); }
      svg("rect", { x: 518, y: 7, width: 58, height: 13, rx: 6.5, fill: c.deep, stroke: c.ring, "stroke-opacity": ".6" }, art);
      const tt = svg("text", { x: 547, y: 17.4, "text-anchor": "middle", "font-size": 9.5, "font-weight": 900, fill: "#fff", "letter-spacing": "1", "font-family": "Arial Black, Arial, sans-serif" }, art); tt.textContent = "TAITO";
      const lg = svg("text", { x: 26, y: 50, "font-size": 23, "font-weight": 900, fill: c.logo, stroke: c.ls, "stroke-width": 1, "paint-order": "stroke", textLength: 98, lengthAdjust: "spacingAndGlyphs", "font-family": "Arial Black, Arial, sans-serif" }, art); lg.textContent = "VEWLIX";
      svg("path", { d: "M138,30 l12,12 l-12,12 l-12,-12 Z", fill: "none", stroke: c.logo, "stroke-width": 1.6 }, art);
      for (const [dx, dy] of [[0, -5], [5, 0], [0, 5], [-5, 0]]) svg("rect", { x: 138 + dx - 3, y: 42 + dy - 3, width: 6, height: 6, fill: c.logo, stroke: c.ls, "stroke-width": 0.6, transform: `rotate(45 ${138 + dx} ${42 + dy})` }, art);
      // stick : cuvette sombre à 4 bossages, anneau gris, boule blanche vue de dessus
      svg("circle", { cx: jx, cy: jy, r: 58, fill: c.deep }, art);
      for (let a = 0; a < 4; a++) { const t = Math.PI / 4 + a * Math.PI / 2; svg("circle", { cx: jx + 54 * Math.cos(t), cy: jy + 54 * Math.sin(t), r: 8, fill: c.deep }, art); }
      svg("circle", { cx: jx, cy: jy, r: 45, fill: c.ring }, art);
      svg("circle", { cx: jx, cy: jy, r: 40, fill: "none", stroke: c.deep, "stroke-opacity": ".55" }, art);
      svg("circle", { cx: jx, cy: jy, r: 35, fill: "none", stroke: "#fff", "stroke-opacity": ".4" }, art);
      svg("circle", { cx: jx, cy: jy, r: 30, fill: "none", stroke: c.base === "#0c0c0d" ? "#55565c" : c.base, "stroke-width": 3 }, art);
      svg("circle", { cx: jx, cy: jy, r: 12, fill: "#000", "fill-opacity": ".5" }, art);
      lever = svg("g", { style: "transition:transform .08s" }, art);
      svg("circle", { cx: jx, cy: jy, r: p.ball, fill: "url(#x2stBallW)", filter: "url(#x2stShadow)" }, lever);
      svg("ellipse", { cx: jx - 7, cy: jy - 8, rx: 7, ry: 4.5, fill: "#fff", "fill-opacity": ".7" }, lever);
      // bloc des boutons : contour sombre commun, anneaux gris, trous
      for (const [x, y, R] of p.pos) svg("circle", { cx: x, cy: y, r: R + 11, fill: c.deep }, art);
      for (const [x, y, R] of p.pos) svg("circle", { cx: x, cy: y, r: R + 5.5, fill: c.ring }, art);
      for (const [x, y, R] of p.pos) svg("circle", { cx: x, cy: y, r: R + 1, fill: "#0b0b0e" }, art);
      // START 1P
      svg("circle", { cx: 556, cy: 116, r: 29, fill: c.deep }, art);
      svg("circle", { cx: 556, cy: 116, r: 21, fill: c.ring }, art);
      svg("circle", { cx: 556, cy: 116, r: 15, fill: "#111114" }, art);
      svg("circle", { cx: 538, cy: 152, r: 3.5, fill: c.ring }, art);
      const st = svg("text", { x: 545, y: 155, "font-size": 7.5, fill: c.logo, "letter-spacing": "1", "font-family": "Arial, sans-serif" }, art); st.textContent = "START";
    };
    const drawNeo = (p) => {
      const h = p.h, [jx, jy] = p.lever, RED = "#d20a11", PY = 70;
      svg("rect", { x: 0, y: 0, width: W, height: h, rx: 6, fill: "#050505" }, art); // meuble noir
      // bandeau du haut : contour blanc arrondi, START 1P, cadre blanc du crédit
      svg("rect", { x: 10, y: 10, width: W - 20, height: 44, rx: 22, fill: "none", stroke: "#fff", "stroke-width": 1.6 }, art);
      const ring = (x, y, r, g) => { svg("circle", { cx: x, cy: y, r, fill: "#0a0a0a", stroke: "#cfcfd4", "stroke-width": 1 }, g);
        for (const k of [0.7, 0.42]) svg("circle", { cx: x, cy: y, r: r * k, fill: "none", stroke: "#cfcfd4", "stroke-width": 0.8 }, g);
        for (let a = 0; a < 4; a++) { const t = a * Math.PI / 4; svg("line", { x1: x - r * Math.cos(t), y1: y - r * Math.sin(t), x2: x + r * Math.cos(t), y2: y + r * Math.sin(t), stroke: "#cfcfd4", "stroke-width": 0.6 }, g); } };
      ring(38, 32, 12, art);
      for (const [i, t] of ["LEFT", "PLAYER", "START"].entries()) { const e = svg("text", { x: 92, y: 22 + i * 11, "text-anchor": "middle", "font-size": 10, "font-weight": 700, fill: "#fff", "font-family": "Arial, sans-serif" }, art); e.textContent = t; }
      svg("rect", { x: 124, y: 11, width: 46, height: 42, fill: "#fff" }, art);
      svg("rect", { x: 132, y: 21, width: 30, height: 18, fill: "#050505" }, art);
      for (const x of [470, 504, 538, 572]) ring(x, 32, 9, art);
      // panneau rouge et rayures (une large, une fine) en diagonale, découpées au panneau
      const cid = "x2neoClip";
      if (!s.querySelector("#" + cid)) { const cp = svg("clipPath", { id: cid }, defs); svg("rect", { x: 8, y: PY, width: W - 16, height: h - PY - 8, rx: 20 }, cp); }
      svg("rect", { x: 8, y: PY, width: W - 16, height: h - PY - 8, rx: 20, fill: RED }, art);
      const st = svg("g", { "clip-path": `url(#${cid})` }, art), k = 0.62, dy = h - PY;
      for (let x0 = -150; x0 <= 300; x0 += 76) {
        const band = (o, w) => svg("path", { d: `M${x0 + o},${PY} l${w},0 l${k * dy},${dy} l${-w},0 Z`, fill: "#fff" }, st);
        band(0, 13); band(19, 4.5);
      }
      // logo au centre de la borne (bord droit du panneau 1P)
      const t1 = svg("text", { x: 538, y: 196, "text-anchor": "middle", "font-size": 19, "font-weight": 700, fill: "#fff", "font-family": "Times New Roman, serif", "letter-spacing": "0.5" }, art); t1.textContent = "NEO·GEO";
      const t2 = svg("text", { x: 538, y: 222, "text-anchor": "middle", "font-size": 25, "font-weight": 900, "font-style": "italic", fill: "#fff", "font-family": "Arial Black, Arial, sans-serif" }, art); t2.textContent = "MVS";
      const t3 = svg("text", { x: 538, y: 241, "text-anchor": "middle", "font-size": 11, "font-weight": 900, fill: "#fff", "letter-spacing": "1", "font-family": "Arial Black, Arial, sans-serif" }, art); t3.textContent = "SNK";
      // trous des boutons (décor à cercles concentriques autour)
      for (const [x, y, R] of p.pos) { svg("circle", { cx: x, cy: y, r: R + 5, fill: "#000", "fill-opacity": ".35" }, art); svg("circle", { cx: x, cy: y, r: R + 5, fill: "none", stroke: "#000", "stroke-opacity": ".7", "stroke-width": 1 }, art); }
      // stick : trou à cercles concentriques, boule noire vue de biais au bout de la tige
      ring(jx, jy, 30, art);
      lever = svg("g", { style: "transition:transform .08s" }, art);
      svg("rect", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: "#a7acbc" }, lever);
      svg("circle", { cx: jx, cy: jy - 32, r: p.ball, fill: "url(#x2stBallK)", filter: "url(#x2stShadow)" }, lever);
      svg("ellipse", { cx: jx - p.ball * 0.25, cy: jy - 32 - p.ball * 0.42, rx: p.ball * 0.38, ry: p.ball * 0.24, fill: "#fff", "fill-opacity": ".35" }, lever);
    };
    const drawSf2 = (p) => {
      const h = p.h, [jx, jy] = p.lever, YEL = "#f2d21b";
      // granit : gris moucheté de noir et de blanc (bruit seuillé)
      if (!s.querySelector("#x2granite")) {
        const f = svg("filter", { id: "x2granite", x: 0, y: 0, width: "100%", height: "100%" }, defs);
        svg("feTurbulence", { type: "fractalNoise", baseFrequency: "0.6", numOctaves: 2, seed: 7, result: "n" }, f);
        svg("feColorMatrix", { in: "n", type: "matrix", values: "0 0 0 0 0  0 0 0 0 0  0 0 0 0 0  -14 0 0 0 4.6", result: "k" }, f);
        svg("feColorMatrix", { in: "n", type: "matrix", values: "0 0 0 0 1  0 0 0 0 1  0 0 0 0 1  14 0 0 0 -9.6", result: "w" }, f);
        svg("feFlood", { "flood-color": "#a7acaa", result: "g" }, f);
        const m = svg("feMerge", { result: "m" }, f); for (const i of ["g", "k", "w"]) svg("feMergeNode", { in: i }, m);
        svg("feComposite", { in: "m", in2: "SourceAlpha", operator: "in" }, f);
      }
      svg("rect", { x: 2, y: 2, width: W - 4, height: h - 4, rx: 8, fill: "#000", filter: "url(#x2granite)", stroke: "#3c3f3e", "stroke-width": 1.5 }, art);
      for (const [x, y] of [[14, 70], [14, h - 70], [W - 14, 70], [W - 14, h - 70]]) svg("circle", { cx: x, cy: y, r: 3.5, fill: "#fff", stroke: "#555", "stroke-width": 0.8 }, art);
      // carte d'instructions jaune
      svg("rect", { x: 30, y: 14, width: 74, height: 58, fill: "#e9e23c", stroke: "#222", "stroke-width": 1 }, art);
      for (let i = 0; i < 9; i++) svg("line", { x1: 36, x2: i === 8 ? 72 : 98, y1: 24 + i * 5.5, y2: 24 + i * 5.5, stroke: "#333", "stroke-width": 1.1, "stroke-dasharray": "3 1.2 5 1.2 2 1.2" }, art);
      // START 1P : pictogramme dans un carré noir, gros bouton blanc ; grille du haut-parleur
      svg("rect", { x: 196, y: 26, width: 22, height: 30, fill: "#000" }, art);
      svg("circle", { cx: 207, cy: 34, r: 3.2, fill: "#fff" }, art);
      svg("path", { d: "M201,52 l2,-12 h8 l2,12 h-3 l-1,-7 h-4 l-1,7 Z", fill: "#fff" }, art);
      svg("circle", { cx: 244, cy: 41, r: 22, fill: "#fff", stroke: "#000", "stroke-width": 1.5 }, art);
      const off = svg("text", { x: 244, y: 13, "text-anchor": "middle", "font-size": 8, "font-weight": 900, fill: "#000", "font-family": "Arial, sans-serif" }, art); off.textContent = "START";
      for (let r = 0; r < 4; r++) for (let c = 0; c <= r; c++) svg("circle", { cx: 540 + (c - r / 2) * 14, cy: 22 + r * 12, r: 3.8, fill: "#fff", stroke: "#666", "stroke-width": 0.6 }, art);
      // stick : disque noir, étoile jaune à 8 branches, mouvements autour
      svg("circle", { cx: jx, cy: jy, r: 78, fill: "#060606" }, art);
      const pts = []; for (let i = 0; i < 16; i++) { const a = -Math.PI / 2 + i * Math.PI / 8, r = i % 2 ? 21 : 46; pts.push(`${(jx + r * Math.cos(a)).toFixed(1)},${(jy + r * Math.sin(a)).toFixed(1)}`); }
      svg("polygon", { points: pts.join(" "), fill: YEL }, art);
      svg("circle", { cx: jx, cy: jy, r: 19, fill: "#fff" }, art);
      const mv = [["JUMP", 0, -60], ["BACK", -41, -46], ["FLIP", -41, -39], ["FORWARD", 41, -46], ["FLIP", 41, -39], ["BACK", -60, -4], ["DEFENSE", -60, 4], ["FORWARD", 59, 0],
        ["DEFENSIVE", -43, 41], ["CROUCH", -43, 48], ["OFFENSIVE", 43, 41], ["CROUCH", 43, 48], ["CROUCH", 0, 66]];
      for (const [t, dx, dy] of mv) { const e = svg("text", { x: jx + dx, y: jy + dy + 2, "text-anchor": "middle", "font-size": 5.8, "font-weight": 900, fill: "#fff", "font-family": "Arial, sans-serif" }, art); e.textContent = t; }
      lever = svg("g", { style: "transition:transform .08s" }, art);
      svg("circle", { cx: jx, cy: jy, r: 7, fill: "#222" }, lever);
      svg("circle", { cx: jx, cy: jy, r: p.ball, fill: "url(#x2stBall)", filter: "url(#x2stShadow)" }, lever);
      svg("ellipse", { cx: jx - p.ball * 0.28, cy: jy - p.ball * 0.34, rx: p.ball * 0.32, ry: p.ball * 0.2, fill: "#fff", "fill-opacity": ".4" }, lever);
      // bloc des boutons : PUNCH en haut, KICK en bas, noms des coups au-dessus et en dessous des rangées
      const n = p.pos.length / 2, top = p.pos.slice(0, n), bot = p.pos.slice(n), R = p.pos[0][2];
      const x0 = Math.min(...p.pos.map((q) => q[0])) - R - 12, x1 = Math.max(...p.pos.map((q) => q[0])) + R + 12, cx = (x0 + x1) / 2;
      svg("rect", { x: x0, y: top[0][1] - R - 26, width: x1 - x0, height: bot[0][1] - top[0][1] + 2 * R + 52, rx: 14, fill: "#060606" }, art);
      const tab = (t, y) => { svg("rect", { x: cx - 38, y: y - 12, width: 76, height: 17, fill: "#fff", stroke: "#000" }, art); const e = svg("text", { x: cx, y: y + 1.5, "text-anchor": "middle", "font-size": 13, "font-weight": 900, fill: "#000", "font-family": "Arial Black, Arial, sans-serif" }, art); e.textContent = t; };
      tab("PUNCH", top[0][1] - R - 30); tab("KICK", bot[0][1] + R + 37);
      const names = (row, list, dy) => row.forEach(([x, y], i) => { if (!list[i]) return; const e = svg("text", { x, y: y + dy, "text-anchor": "middle", "font-size": 9, "font-weight": 900, fill: "#fff", "font-family": "Arial, sans-serif" }, art); e.textContent = list[i]; });
      names(top, ["JAB", "STRONG", "FIERCE"], -R - 8); names(bot, ["SHORT", "FORWARD", "ROUNDHOUSE"], R + 22);
      for (const [x, y, r] of p.pos) svg("circle", { cx: x, cy: y, r: r + 2, fill: "#fff" }, art); // trous blancs du décor
      // logo CAPCOM
      svg("rect", { x: 500, y: h - 46, width: 88, height: 24, rx: 3, fill: "#d8141b", stroke: "#fff", "stroke-width": 1.5 }, art);
      const lg = svg("text", { x: 544, y: h - 28.5, "text-anchor": "middle", "font-size": 15, "font-weight": 900, fill: "#fff", stroke: "#1b2f8a", "stroke-width": 0.8, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif", textLength: 78, lengthAdjust: "spacingAndGlyphs" }, art); lg.textContent = "CAPCOM";
    };
    const drawNaomi = (p) => {
      const h = p.h, [jx, jy] = p.lever, OR = "#f7931e";
      if (!s.querySelector("#x2naoBg")) {
        grad("x2naoBg", [["0", "#120a06"], [".18", "#3a1a06"], [".42", "#c9520c"], [".68", "#f39a1c"], ["1", "#fcd23e"]], { x1: 0, y1: 0, x2: 0, y2: 1 });
        grad("x2naoGlow", [["0", "#fff6c4", ".75"], [".5", "#ffd24a", ".25"], ["1", "#ffb000", "0"]], { cx: ".5", cy: ".5", r: ".5" }, "radialGradient");
        const f = svg("filter", { id: "x2naoBlur", x: "-20%", y: "-50%", width: "140%", height: "200%" }, defs);
        svg("feGaussianBlur", { stdDeviation: "3" }, f);
      }
      svg("rect", { x: 0, y: 0, width: W, height: h, rx: 8, fill: OR }, art); // cadre orange
      // fond : haut droit, coin bas gauche arrondi comme le panneau
      const fond = `M10,8 H${W} V${h - 14} H58 Q14,${h - 14} 10,${h - 58} Z`;
      svg("path", { d: fond, fill: "url(#x2naoBg)" }, art);
      const cid = "x2naoClip";
      if (!s.querySelector("#" + cid)) { const cp = svg("clipPath", { id: cid }, defs); svg("path", { d: fond }, cp); }
      const g = svg("g", { "clip-path": `url(#${cid})` }, art);
      // nuages lumineux et anneaux de « stade » centrés sur le milieu de la borne (bord droit)
      svg("ellipse", { cx: W + 10, cy: h - 40, rx: 260, ry: 95, fill: "url(#x2naoGlow)" }, g);
      for (const [rx, ry, w, op, da] of [[560, 150, 15, ".38", "26 12"], [430, 112, 11, ".32", "20 10"], [300, 78, 8, ".28", "14 8"]])
        svg("ellipse", { cx: W + 10, cy: h - 30, rx, ry, fill: "none", stroke: "#fff3c0", "stroke-width": w, "stroke-opacity": op, "stroke-dasharray": da, filter: "url(#x2naoBlur)" }, g);
      for (const [x, y, rx, ry] of [[90, 58, 120, 14], [300, 44, 150, 12], [470, 70, 130, 10]])
        svg("ellipse", { cx: x, cy: y, rx, ry, fill: "#f7a73a", "fill-opacity": ".35", filter: "url(#x2naoBlur)" }, g);
      // logo SEGA et 1PLAY (en haut, côté centre)
      const sega = svg("text", { x: 536, y: 40, "text-anchor": "middle", "font-size": 26, "font-weight": 900, fill: "#1d5fd0", stroke: "#fff", "stroke-width": 2.2, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif", textLength: 92, lengthAdjust: "spacingAndGlyphs" }, art); sega.textContent = "SEGA";
      const pl = svg("text", { x: 536, y: 62, "text-anchor": "middle", "font-size": 13, "font-weight": 900, fill: "#f5d000", stroke: "#3a1a06", "stroke-width": 1, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif" }, art); pl.textContent = "1PLAY";
      // logo NAOMI et bandeau UNIVERSAL CABINET (en bas, côté centre)
      const na = svg("text", { x: 540, y: 196, "text-anchor": "middle", "font-size": 34, "font-weight": 900, "font-style": "italic", fill: "#121212", stroke: "#fff", "stroke-width": 2.4, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif", textLength: 104, lengthAdjust: "spacingAndGlyphs" }, art); na.textContent = "NAOMI";
      svg("rect", { x: 486, y: 201, width: 108, height: 13, fill: "#d8141b" }, art);
      const uc = svg("text", { x: 540, y: 211, "text-anchor": "middle", "font-size": 9, "font-weight": 900, fill: "#fff", "font-family": "Arial, sans-serif", textLength: 100, lengthAdjust: "spacingAndGlyphs" }, art); uc.textContent = "UNIVERSAL CABINET";
      // trous des boutons et du stick
      for (const [x, y, R] of p.pos) svg("circle", { cx: x, cy: y, r: R + 4, fill: "#120a06", "fill-opacity": ".55" }, art);
      svg("circle", { cx: jx, cy: jy, r: 30, fill: "#0b0706" }, art);
      svg("circle", { cx: jx, cy: jy, r: 30, fill: "none", stroke: "#fff", "stroke-opacity": ".25" }, art);
      lever = svg("g", { style: "transition:transform .08s" }, art);
      svg("rect", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: "#a7acbc" }, lever);
      svg("circle", { cx: jx, cy: jy - 32, r: p.ball, fill: "url(#x2stBallK)", filter: "url(#x2stShadow)" }, lever);
      svg("ellipse", { cx: jx - p.ball * 0.25, cy: jy - 32 - p.ball * 0.42, rx: p.ball * 0.38, ry: p.ball * 0.24, fill: "#fff", "fill-opacity": ".35" }, lever);
    };
    const drawBlast = (p) => {
      const h = p.h, [jx, jy] = p.lever;
      if (!s.querySelector("#x2blBg")) {
        grad("x2blBg", [["0", "#000000"], [".28", "#07030d"], [".46", "#3b1656"], [".6", "#a52a7c"], [".74", "#e0303f"], [".88", "#f0873a"], ["1", "#f6c3d4"]], { x1: 0, y1: 0, x2: 0, y2: 1 });
        grad("x2blChrome", [["0", "#ffffff"], [".45", "#c9cbe6"], [".55", "#5a4a8e"], ["1", "#f2f0ff"]], { x1: 0, y1: 0, x2: 0, y2: 1 });
        grad("x2blArrow", [["0", "#ff5a4a"], [".5", "#c8101a"], ["1", "#6a0408"]], { x1: 0, y1: 0, x2: 0, y2: 1 });
        const f = svg("filter", { id: "x2blBlur", x: "-30%", y: "-200%", width: "160%", height: "500%" }, defs);
        svg("feGaussianBlur", { stdDeviation: "7 3" }, f);
      }
      // panneau : haut droit, coin bas gauche coupé en courbe
      const fond = `M0,0 H${W} V${h} H70 Q22,${h} 6,${h - 44} L0,${h - 70} Z`;
      svg("path", { d: fond, fill: "url(#x2blBg)" }, art);
      const cid = "x2blClip";
      if (!s.querySelector("#" + cid)) { const cp = svg("clipPath", { id: cid }, defs); svg("path", { d: fond }, cp); }
      const g = svg("g", { "clip-path": `url(#${cid})` }, art);
      // traînées de lumière légèrement inclinées
      for (const [x, y, rx, ry, c, op] of [[160, 120, 230, 12, "#8a3fc0", ".55"], [420, 104, 260, 10, "#c05ab8", ".5"], [210, 168, 260, 16, "#ff4a8a", ".45"],
        [480, 150, 200, 9, "#ffffff", ".55"], [120, 196, 200, 12, "#ff7a3a", ".5"], [400, 214, 260, 14, "#ffb070", ".45"], [90, 150, 120, 7, "#ffffff", ".7"]])
        svg("ellipse", { cx: x, cy: y, rx, ry, fill: c, "fill-opacity": op, filter: "url(#x2blBlur)", transform: `rotate(-7 ${x} ${y})` }, g);
      // logo SEGA, flèche « 1 », 1PLAY, logo BLAST CITY (côté centre de la borne)
      const sega = svg("text", { x: 534, y: 38, "text-anchor": "middle", "font-size": 24, "font-weight": 900, fill: "#1d5fd0", stroke: "#fff", "stroke-width": 2.2, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif", textLength: 86, lengthAdjust: "spacingAndGlyphs" }, art); sega.textContent = "SEGA";
      svg("path", { d: "M508,92 L526,64 V78 H548 V106 H526 V120 Z", fill: "url(#x2blArrow)", stroke: "#e6e8f4", "stroke-width": 2.2, "stroke-linejoin": "round" }, art);
      const one = svg("text", { x: 538, y: 99, "text-anchor": "middle", "font-size": 18, "font-weight": 900, fill: "#fff", "font-family": "Arial Black, Arial, sans-serif" }, art); one.textContent = "1";
      const pl = svg("text", { x: 534, y: 142, "text-anchor": "middle", "font-size": 13, "font-weight": 900, fill: "#f5e400", stroke: "#200818", "stroke-width": 1, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif" }, art); pl.textContent = "1PLAY";
      const bc = svg("text", { x: 534, y: 182, "text-anchor": "middle", "font-size": 30, "font-weight": 900, "font-style": "italic", fill: "url(#x2blChrome)", stroke: "#2a0a24", "stroke-width": 1.6, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif", textLength: 112, lengthAdjust: "spacingAndGlyphs" }, art); bc.textContent = "BLAST";
      const bc2 = svg("text", { x: 534, y: 210, "text-anchor": "middle", "font-size": 24, "font-weight": 900, "font-style": "italic", fill: "url(#x2blChrome)", stroke: "#2a0a24", "stroke-width": 1.4, "paint-order": "stroke", "font-family": "Arial Black, Arial, sans-serif", textLength: 88, lengthAdjust: "spacingAndGlyphs" }, art); bc2.textContent = "CITY";
      const tg = svg("text", { x: 534, y: 228, "text-anchor": "middle", "font-size": 8, "font-weight": 700, "font-style": "italic", fill: "#1a0614", "font-family": "Arial, sans-serif" }, art); tg.textContent = "New sound & graphics";
      // trous des boutons et du stick
      for (const [x, y, R] of p.pos) svg("circle", { cx: x, cy: y, r: R + 4, fill: "#000", "fill-opacity": ".55" }, art);
      svg("circle", { cx: jx, cy: jy, r: 30, fill: "#050307" }, art);
      svg("circle", { cx: jx, cy: jy, r: 30, fill: "none", stroke: "#fff", "stroke-opacity": ".25" }, art);
      lever = svg("g", { style: "transition:transform .08s" }, art);
      svg("rect", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: "#a7acbc" }, lever);
      svg("circle", { cx: jx, cy: jy - 32, r: p.ball, fill: "url(#x2stBallK)", filter: "url(#x2stShadow)" }, lever);
      svg("ellipse", { cx: jx - p.ball * 0.25, cy: jy - 32 - p.ball * 0.42, rx: p.ball * 0.38, ry: p.ball * 0.24, fill: "#fff", "fill-opacity": ".35" }, lever);
    };
    const drawSkin = (sk, p) => {
      if (sk.vec) return sk.vec.blast ? drawBlast(p) : sk.vec.naomi ? drawNaomi(p) : sk.vec.sf2 ? drawSf2(p) : sk.vec.neo ? drawNeo(p) : drawVewlix(sk.vec, p);
      if (sk.plaque) svg("rect", { x: 27, y: 8, width: 204, height: 67, rx: 10, fill: "#f6f2e7" }, art); // case vide du gabarit Astro City
      const im = svg("image", { x: 0, y: 0, width: W, height: p.h, preserveAspectRatio: "none" }, art);
      im.setAttribute("href", p.img);
      const [jx, jy] = p.lever, r = p.ball;
      if (sk.gate) { // Astro City : trou du levier, boule vue de biais au bout de la tige
        svg("circle", { cx: jx, cy: jy, r: r * 1.02, fill: "#0b0c12" }, art);
        lever = svg("g", { style: "transition:transform .08s" }, art);
        const rb = p.pos[0][2]; // boule de la taille des boutons
        svg("rect", { x: jx - 4, y: jy - 30, width: 8, height: 32, rx: 3, fill: "#9aa0b4" }, lever);
        svg("circle", { cx: jx, cy: jy - 32, r: rb, fill: `url(#${sk.ballGrad})`, filter: "url(#x2stShadow)" }, lever);
        svg("ellipse", { cx: jx - rb * 0.25, cy: jy - 32 - rb * 0.42, rx: rb * 0.38, ry: rb * 0.24, fill: "#fff", "fill-opacity": ".35" }, lever);
      } else { // Egret II : boule vue de dessus, comme sur la photo
        svg("circle", { cx: jx, cy: jy, r: r * 0.3, fill: "#000", "fill-opacity": ".55" }, art);
        lever = svg("g", { style: "transition:transform .08s" }, art);
        svg("circle", { cx: jx, cy: jy, r, fill: `url(#${sk.ballGrad})`, filter: "url(#x2stShadow)" }, lever);
        svg("ellipse", { cx: jx - r * 0.3, cy: jy - r * 0.35, rx: r * 0.28, ry: r * 0.18, fill: "#fff", "fill-opacity": ".3" }, lever);
      }
    };
    const ensureArt = (kind) => {
      if (artKind === kind) return;
      artKind = kind; art.replaceChildren();
      if (kind.startsWith("skin:")) { const [, t, n] = kind.split(":"), sk = SKINS[t], p = sk[n]; s.setAttribute("viewBox", `0 0 ${W} ${p.h.toFixed(1)}`); s.style.maxWidth = "640px"; drawSkin(sk, p); return; }
      s.setAttribute("viewBox", kind === "pad" ? "60 0 480 292" : `0 0 ${W} ${H}`);
      s.style.maxWidth = kind === "pad" ? "540px" : "640px";
      (kind === "pad" ? drawPad : drawStick)();
    };

    // palette
    const pal = el("div", "mt-2 flex flex-col items-center gap-2");
    const palT = el("div", "text-xs text-muted-foreground");
    const chips = el("div", "flex flex-wrap justify-center gap-1.5");
    const legend = el("div", "text-[11px] text-muted-foreground");
    legend.textContent = FAM.legend;
    const live = el("div", "text-[11px]"); live.style.color = "#7d8399";
    pal.append(palT, chips, legend);
    let chipEls = [];
    const makeChips = () => { chips.replaceChildren(); legend.textContent = FAM.legend; chipEls = CHOICES.map((k) => {
      const c = el("button", "flex items-center gap-1.5 rounded-full border border-input px-2.5 py-1 text-xs");
      c.style.cssText = "background:color-mix(in oklab, currentColor 6%, transparent);cursor:pointer";
      const dots = el("span", "flex");
      for (const ch of k.split("")) { const d = el("span"); d.style.cssText = `width:9px;height:9px;border-radius:50%;margin-right:-2px;border:1px solid #0006;background:${COLORS[ch] || "#888"}`; dots.append(d); }
      c.append(dots, el("span", "", k ? label(k) : "Rien"));
      c.addEventListener("click", () => { curMap()[keys()[selI]] = k; save(); });
      chips.append(c);
      return { c, k };
    }); };
    makeChips();

    let selI = 0, btns = [], builtFor = "", liveGp = null;
    let state = { on: false, map: { ...DEFAULT }, pmap: { ...DEFAULTPAD }, panel: "auto", player: 1 };
    const detectedKind = () => (liveGp ? kindOf(liveGp.id) : (PADS[0] && PADS[0].kind) || null);
    const shown = () => (state.panel !== "auto" ? state.panel : panelOf(detectedKind() || "stick8"));
    const keys = () => PANELS[shown()].keys;
    const isPad = () => PANELS[shown()].art === "pad";
    const curMap = () => (isPad() ? state.pmap : state.map);
    const autoMap = () => (isPad() ? DEFAULTPAD : shown() === "six" ? DEFAULT6 : DEFAULT);
    // habillage du thème actif pour le schéma affiché : { sk, p, key } ou null
    const skinNow = () => {
      const t = document.documentElement.dataset.x2theme, sk = SKINS[t];
      if (!sk) return null;
      const n = shown() === "six" ? "six" : shown() === "xbox" || shown() === "lb" ? "eight" : null;
      return n && (sk.vec || sk[n].img) ? { sk, p: sk[n], key: `skin:${t}:${n}` } : null;
    };
    const look = () => shown() + "@" + ((skinNow() || {}).key || "");

    const makeButtons = () => {
      btnLayer.replaceChildren();
      builtFor = look();
      const sn = skinNow();
      btns = (sn ? sn.p.pos : POS[shown()]).map(([x, y, R], i) => {
        const g = svg("g", { style: "cursor:pointer" }, btnLayer);
        const halo = svg("circle", { cx: x, cy: y, r: R + 6, fill: "none", stroke: "#f59e0b", "stroke-width": 3, opacity: 0 }, g);
        svg("circle", { cx: x, cy: y + 3, r: R + 2.5, fill: "#06070b" }, g);
        const face = svg("g", { filter: "url(#x2stShadow)" }, g);
        svg("circle", { cx: x, cy: y, r: R, fill: "url(#x2stShine)", "pointer-events": "none" }, g);
        svg("circle", { cx: x, cy: y, r: R, fill: "none", stroke: "#000", "stroke-opacity": ".45", "stroke-width": 1.5 }, g);
        const txt = svg("text", { x, y: y + 5, "text-anchor": "middle", "font-size": 14, "font-weight": 700, fill: "#fff", style: "paint-order:stroke;stroke:#0008;stroke-width:3px;pointer-events:none" }, g);
        const pc = isPad() ? CAP_PAD[i] : null;
        // légende : sous le bouton (Astro City : dans l'anneau noir ; Egret II : en blanc détouré sur le panneau)
        const cap = svg("text", { x: pc ? pc[0] : x, y: pc ? pc[1] : y + R + (sn ? sn.sk.capDy : 17), "text-anchor": pc ? pc[2] : "middle",
          "font-size": pc ? 10 : 11, "font-weight": pc ? 600 : sn && !sn.sk.gate ? 700 : 400, fill: sn ? sn.sk.capFill : "#9097ad", "letter-spacing": "1",
          ...(sn && !sn.sk.gate ? { style: "paint-order:stroke;stroke:#000a;stroke-width:3px" } : {}) }, btnLayer);
        g.addEventListener("click", () => { selI = i; if (!state.on) { state.on = true; save(); } else render(); });
        return { g, halo, face, txt, cap, x, y, R };
      });
    };
    const paint = (b, k) => {
      b.face.replaceChildren();
      const ks = (k || "").split("").filter((c) => COLORS[c]);
      if (!ks.length) svg("circle", { cx: b.x, cy: b.y, r: b.R, fill: "#2a2d3a" }, b.face);
      else if (ks.length === 1) svg("circle", { cx: b.x, cy: b.y, r: b.R, fill: COLORS[ks[0]] }, b.face);
      else ks.forEach((c, j) => { const a0 = -Math.PI / 2 + (2 * Math.PI * j) / ks.length; svg("path", { d: slice(b.x, b.y, b.R, a0, a0 + (2 * Math.PI) / ks.length), fill: COLORS[c] }, b.face); });
      b.txt.textContent = label(k);
      const n = b.txt.textContent.length, f = n <= 2 ? 14 : n <= 3 ? 13 : n <= 5 ? 11.5 : n <= 8 ? 9.5 : 8; // texte qui tient dans le bouton
      b.txt.setAttribute("font-size", (f * (b.R < 24 ? 0.85 : Math.min(1.2, b.R / 27))).toFixed(1));
      b.txt.setAttribute("y", b.y + (b.R < 24 ? 3.5 : 5));
    };
    const renderDet = () => {
      det.replaceChildren();
      const list = PADS.map((p) => [p.name, p.kind]);
      if (liveGp && !list.some(([n]) => liveGp.id.toLowerCase().includes(n.toLowerCase().slice(0, 12)))) list.push([liveGp.id.replace(/\s*\(.*$/, ""), kindOf(liveGp.id)]);
      if (!list.length) det.append(el("span", "text-[11px] text-muted-foreground", "Aucune manette USB détectée : branchez-la et appuyez sur un de ses boutons."));
      for (const [n, k] of list) {
        const c = el("span", "rounded-full border px-2 py-0.5 text-[11px]");
        c.style.cssText = "background:color-mix(in oklab, var(--primary) 12%, transparent);border-color:color-mix(in oklab, var(--primary) 40%, transparent)";
        c.textContent = "● " + n + " — " + KIND[k];
        det.append(c);
      }
    };
    const render = () => {
      if (useFam()) { makeChips(); const ta = envBox(); if (ta) state = parse(ta.value); builtFor = ""; }
      const sn = skinNow();
      ensureArt(sn ? sn.key : PANELS[shown()].art);
      if (builtFor !== look()) { makeButtons(); if (selI >= keys().length) selI = 0; }
      const ks = keys(), map = state.on ? curMap() : autoMap();
      btns.forEach((b, i) => { paint(b, map[ks[i]]); b.cap.textContent = PHYS[ks[i]]; b.halo.setAttribute("opacity", state.on && i === selI ? 1 : 0); });
      s.style.opacity = state.on ? "1" : ".75";
      pal.style.display = state.on ? "" : "none";
      reset.disabled = !state.on; reset.style.opacity = state.on ? "1" : ".4";
      on.checked = state.on; panel.value = state.panel; player.value = state.player;
      palT.textContent = `Bouton ${PHYS[ks[selI]]} ${isPad() ? "de la manette" : "du stick"} :`;
      for (const { c, k } of chipEls) { const act = (curMap()[ks[selI]] || "") === k; c.style.borderColor = act ? "var(--primary)" : ""; c.style.boxShadow = act ? "0 0 0 1px var(--primary) inset" : ""; }
      renderDet();
    };
    const save = () => { const ta = envBox(); if (ta) write(ta, state); render(); };
    on.addEventListener("change", () => { state.on = on.checked; save(); });
    player.addEventListener("change", () => { state.player = +player.value; save(); });
    panel.addEventListener("change", () => { state.panel = panel.value; selI = 0; save(); });
    reset.addEventListener("click", () => { if (isPad()) state.pmap = { ...DEFAULTPAD }; else state.map = { ...(shown() === "six" ? DEFAULT6 : DEFAULT) }; save(); });

    // détection en direct (API Gamepad) : le schéma bascule sur l'appareil branché
    let lastKey = "";
    const tick = () => {
      if (!box.isConnected) return;
      const gp = (navigator.getGamepads ? [...navigator.getGamepads()] : []).find((p) => p && !isDeckId(p.id)) || null;
      const key = gp ? gp.id : "";
      if (key !== lastKey) { lastKey = key; liveGp = gp; render(); }
      liveGp = gp;
      const ks = keys();
      btns.forEach((b, i) => {
        const bt = gp && gp.buttons[GP_INDEX[ks[i]]];
        const down = !!bt && (bt.pressed || bt.value > 0.5);
        b.face.setAttribute("filter", down ? "url(#x2stGlow)" : "url(#x2stShadow)");
        b.g.style.transform = down ? "translateY(2px)" : "";
      });
      if (lever) {
        if (gp) {
          const ax = gp.axes || [], dx = (ax[0] || 0) + (gp.buttons[15]?.pressed ? 1 : 0) - (gp.buttons[14]?.pressed ? 1 : 0), dy = (ax[1] || 0) + (gp.buttons[13]?.pressed ? 1 : 0) - (gp.buttons[12]?.pressed ? 1 : 0);
          const m = artKind === "pad" ? 8 : 14;
          lever.style.transform = `translate(${Math.max(-1, Math.min(1, dx)) * m}px, ${Math.max(-1, Math.min(1, dy)) * m}px)`;
          live.textContent = "Détectée en direct : " + gp.id.replace(/\s*\(.*$/, "") + " — appuyez sur ses boutons pour les voir s'allumer.";
        } else { lever.style.transform = ""; live.textContent = "Appuyez sur un bouton de la manette ou du stick pour la détecter en direct."; }
      }
      requestAnimationFrame(tick);
    };
    window.addEventListener("gamepadconnected", () => { lastKey = "?"; });
    window.addEventListener("gamepaddisconnected", () => { lastKey = "?"; });
    requestAnimationFrame(tick);

    box.append(head, s, live, pal);
    box.x2sync = () => { const ta = envBox(); if (!ta) return; if (useFam()) { makeChips(); builtFor = ""; } state = parse(ta.value); render(); };
    window.addEventListener("hashchange", () => { if (box.isConnected) setTimeout(box.x2sync, 50); });
    document.addEventListener("x2theme", () => { if (box.isConnected) render(); });
    return box;
  };

  const place = () => {
    const title = [...document.querySelectorAll("div,h3,h2")].find((e) => e.children.length === 0 && TITLE_RX.test(e.textContent.trim()));
    const old = document.querySelector("[data-x2stick]");
    if (!title || !envBox()) { if (old) old.remove(); return; }
    const tn = title.firstChild;
    if (tn && tn.nodeType === 3 && tn.nodeValue !== "Configuration Steam Deck") tn.nodeValue = "Configuration Steam Deck";
    const card = title.closest(".surface");
    if (!card) return;
    const content = card.lastElementChild;
    let box = old;
    if (!box || !content.contains(box)) { if (box) box.remove(); box = build(); content.append(box); box.x2sync(); }
    else if (content.lastElementChild !== box) content.append(box);
  };
  let pending = false;
  new MutationObserver(() => { if (!pending) { pending = true; requestAnimationFrame(() => { pending = false; place(); }); } })
    .observe(document.documentElement, { childList: true, subtree: true });
  document.addEventListener("input", (e) => { if (e.target === envBox()) { const b = document.querySelector("[data-x2stick]"); if (b) b.x2sync(); } }, true);
  place();
})();
// Thèmes du launcher : « Arcade (d'origine) », « Sega Astro City » (caisse ivoire, bleu Sega) et
// « Taito Egret II » (caisse noire, rouge et bleu Taito). Ligne « Thème » dans À propos > Launcher.
// Le choix est gardé dans le localStorage du launcher (clé x2-theme) et appliqué à chaque démarrage.
(() => {
  if (window.__x2theme) return;
  window.__x2theme = true;
  const KEY = "x2-theme";
  const THEMES = [
    ["", "Arcade (d'origine)"],
    ["astro", "Sega Astro City"],
    ["egret", "Taito Egret II"],
    ["vewlix-blue", "Taito Vewlix (bleu)"],
    ["vewlix-black", "Taito Vewlix (noir)"],
    ["vewlix-red", "Taito Vewlix (rouge)"],
    ["vewlix-yellow", "Taito Vewlix (jaune)"],
    ["vewlix-grey", "Taito Vewlix (gris)"],
    ["neogeo", "SNK Neo Geo MVS"],
    ["sf2", "Capcom Street Fighter II"],
    ["naomi", "Sega Naomi Universal"],
    ["blast", "Sega Blast City"],
  ];
  // Vewlix : interface sombre (meuble noir), couleur principale = coloris du panneau ; filets horizontaux en fond
  const VEWUI = {
    blue: { p: "#1a86d6", pf: "#ffffff", fg: "#eef3fb", bg: "#0a1224", card: "#111c33", pop: "#16223d", sec: "#1a2846", mf: "#9aa8c4", acc: "#22315a", side: "#0c1528", c2: "#6fb8f2", line: "#130e73" },
    black: { p: "#e9e9ec", pf: "#0a0a0a", fg: "#f2f2f4", bg: "#000000", card: "#0f0f10", pop: "#161618", sec: "#1a1a1c", mf: "#9a9aa0", acc: "#242427", side: "#060606", c2: "#bdbdc4", line: "#3a3a3e" },
    red: { p: "#e0170f", pf: "#ffffff", fg: "#f8eeee", bg: "#120909", card: "#1e1112", pop: "#251618", sec: "#2b191b", mf: "#bfa6a6", acc: "#352021", side: "#0e0707", c2: "#ff7a5c", line: "#e0170f" },
    yellow: { p: "#fbb105", pf: "#1a1405", fg: "#f8f4ea", bg: "#12100a", card: "#1d1a10", pop: "#242012", sec: "#2b2616", mf: "#bcb196", acc: "#352e19", side: "#0e0c07", c2: "#ffd35c", line: "#fbb105" },
    grey: { p: "#c6c6cb", pf: "#1b1b1d", fg: "#f2f2f4", bg: "#2a2a2d", card: "#36363a", pop: "#3e3e43", sec: "#434348", mf: "#b6b6bc", acc: "#4d4d53", side: "#232326", c2: "#e2e2e8", line: "#8e8e94" },
  };
  // Neo Geo MVS : meuble noir, rouge du panneau, jaune et bleu du logo ; filet rouge et blanc en haut
  const NEOUI = { p: "#e3141b", pf: "#ffffff", fg: "#f6f1f1", bg: "#070707", card: "#141213", pop: "#1b1819", sec: "#221d1e", mf: "#b3a9aa", acc: "#2e2425", side: "#000000", c2: "#f5c400", line: "#ffffff" };
  // Street Fighter II : granit anthracite, jaune de l'étoile du stick, rouge Capcom
  const SF2UI = { p: "#f2d21b", pf: "#111111", fg: "#f1f2f1", bg: "#151617", card: "#1e2021", pop: "#25282a", sec: "#2b2e30", mf: "#a9aeac", acc: "#34383a", side: "#0d0e0f", c2: "#ff4a44", line: "#d8141b" };
  // Naomi Universal : brun très sombre (haut du panneau), orange du cadre, jaune du dégradé
  const NAOUI = { p: "#f7931e", pf: "#1a0d02", fg: "#f7efe6", bg: "#110b07", card: "#1b130d", pop: "#231912", sec: "#2a1e15", mf: "#b9a796", acc: "#35261a", side: "#0b0704", c2: "#fcd23e", line: "#fcd23e" };
  // Blast City : nuit violette, magenta des traînées, jaune du 1PLAY ; filet magenta et orange en haut
  const BLASTUI = { p: "#e0357f", pf: "#ffffff", fg: "#f5eef6", bg: "#0a060e", card: "#151019", pop: "#1c1522", sec: "#231a2a", mf: "#b3a6bd", acc: "#2f2238", side: "#050307", c2: "#f5e400", line: "#f0873a" };
  const uiCss = (t, k, c) => `
html[data-x2theme="${t}"] {
  --background: ${c.bg}; --foreground: ${c.fg};
  --card: ${c.card}; --card-foreground: ${c.fg};
  --popover: ${c.pop}; --popover-foreground: ${c.fg};
  --primary: ${c.p}; --primary-foreground: ${c.pf};
  --secondary: ${c.sec}; --secondary-foreground: ${c.fg};
  --muted: ${c.sec}; --muted-foreground: ${c.mf};
  --accent: ${c.acc}; --accent-foreground: ${c.fg};
  --destructive: ${k === "red" ? "#ff9a3d" : "#ff5a5a"};
  --border: rgb(255 255 255 / 0.08); --input: rgb(255 255 255 / 0.16);
  --ring: ${c.c2};
  --sidebar: ${c.side}; --sidebar-foreground: ${c.fg};
  --sidebar-primary: ${c.p}; --sidebar-primary-foreground: ${c.pf};
  --sidebar-accent: color-mix(in oklab, ${c.p} 20%, transparent); --sidebar-accent-foreground: ${c.fg};
  --sidebar-border: rgb(255 255 255 / 0.07); --sidebar-ring: ${c.c2};
  --x2-amber: ${c.p}; --x2-cyan: ${c.c2}; --x2-pink: ${k === "red" ? "#ff9a3d" : "#ff5a5a"}; --x2-lime: #5cc85c;
}
html[data-x2theme="${t}"] body { background-image: linear-gradient(${c.p}, ${c.p}), linear-gradient(${c.line}, ${c.line}),
  repeating-linear-gradient(transparent 0 8px, rgb(255 255 255 / 0.022) 8px 9px);
  background-size: 100% 4px, 100% 2px, 100% 100%; background-position: 0 0, 0 6px, 0 0; background-repeat: no-repeat, no-repeat, repeat; }`;
  const VEWCSS = Object.entries(VEWUI).map(([k, c]) => uiCss("vewlix-" + k, k, c)).join("") + uiCss("neogeo", "red", NEOUI) + uiCss("sf2", "sf2", SF2UI) + uiCss("naomi", "naomi", NAOUI) + uiCss("blast", "blast", BLASTUI);
  // règles du CSS du launcher qui codent en dur ambre / cyan / rose / vert, réécrites avec les
  // variables --x2-* (générées depuis le CSS compilé du launcher)
  const RULES = "html[data-x2theme] ::selection{background-color:color-mix(in oklab,var(--x2-cyan) 30%,transparent);}html[data-x2theme] .border-cyan{border-color:var(--x2-cyan);}html[data-x2theme] .bg-amber\\/15{background-color:color-mix(in oklab,var(--x2-amber) 15%,transparent);}html[data-x2theme] .bg-cyan{background-color:var(--x2-cyan);}html[data-x2theme] .bg-cyan\\/10{background-color:color-mix(in oklab,var(--x2-cyan) 10%,transparent);}html[data-x2theme] .bg-lime{background-color:var(--x2-lime);}html[data-x2theme] .bg-lime\\/15{background-color:color-mix(in oklab,var(--x2-lime) 15%,transparent);}html[data-x2theme] .bg-lime\\/60{background-color:color-mix(in oklab,var(--x2-lime) 60%,transparent);}html[data-x2theme] .arcade-grid{background-image:linear-gradient(color-mix(in oklab,var(--x2-cyan) 5%,transparent) 1px,#0000 1px),linear-gradient(90deg,color-mix(in oklab,var(--x2-cyan) 5%,transparent) 1px,#0000 1px);}html[data-x2theme] .bg-\\[radial-gradient\\(ellipse_at_top_right\\,rgba\\(255\\,179\\,71\\,0\\.08\\)\\,transparent_50\\%\\)\\,radial-gradient\\(ellipse_at_bottom_left\\,rgba\\(62\\,230\\,255\\,0\\.05\\)\\,transparent_50\\%\\)\\]{background-image:radial-gradient(at 100% 0,color-mix(in oklab,var(--x2-amber) 8%,transparent),#0000 50%),radial-gradient(at 0 100%,color-mix(in oklab,var(--x2-cyan) 5%,transparent),#0000 50%);}html[data-x2theme] .from-amber{--tw-gradient-from:var(--x2-amber);}html[data-x2theme] .from-amber\\/15{--tw-gradient-from:color-mix(in oklab,var(--x2-amber) 15%,transparent);}html[data-x2theme] .from-cyan\\/30{--tw-gradient-from:color-mix(in oklab,var(--x2-cyan) 30%,transparent);}html[data-x2theme] .via-cyan{--tw-gradient-via:var(--x2-cyan);}html[data-x2theme] .to-cyan\\/10{--tw-gradient-to:color-mix(in oklab,var(--x2-cyan) 10%,transparent);}html[data-x2theme] .to-cyan\\/30{--tw-gradient-to:color-mix(in oklab,var(--x2-cyan) 30%,transparent);}html[data-x2theme] .to-pink{--tw-gradient-to:var(--x2-pink);}html[data-x2theme] .text-amber{color:var(--x2-amber);}html[data-x2theme] .text-cyan{color:var(--x2-cyan);}html[data-x2theme] .text-lime{color:var(--x2-lime);}html[data-x2theme] .ring-cyan\\/60{--tw-ring-color:color-mix(in oklab,var(--x2-cyan) 60%,transparent);}html[data-x2theme] .\\[\\&_svg\\]\\:text-cyan svg{color:var(--x2-cyan);}";
  const CSS = `
html[data-x2theme="astro"] {
  color-scheme: light;
  --background: #e6e0d1; --foreground: #172040;
  --card: #f6f2e7; --card-foreground: #172040;
  --popover: #fbf8f1; --popover-foreground: #172040;
  --primary: #1d55c9; --primary-foreground: #ffffff;
  --secondary: #ded7c6; --secondary-foreground: #172040;
  --muted: #ded7c6; --muted-foreground: #5d6377;
  --accent: #d3cbb7; --accent-foreground: #172040;
  --destructive: #d12a3b;
  --border: rgb(23 32 64 / 0.13); --input: rgb(23 32 64 / 0.24);
  --ring: #0b8bd6;
  --sidebar: #d8d1bf; --sidebar-foreground: #172040;
  --sidebar-primary: #1d55c9; --sidebar-primary-foreground: #ffffff;
  --sidebar-accent: rgb(29 85 201 / 0.13); --sidebar-accent-foreground: #172040;
  --sidebar-border: rgb(23 32 64 / 0.10); --sidebar-ring: #0b8bd6;
  --x2-amber: #1d55c9; --x2-cyan: #0b8bd6; --x2-pink: #d12a3b; --x2-lime: #1f9447;
}
html[data-x2theme="egret"] {
  /* Taito Egret II (Mini) : panneau anthracite à damier, bande magenta, boutons bleu-violet, logo vert */
  --background: #141416; --foreground: #f1eef4;
  --card: #222225; --card-foreground: #f1eef4;
  --popover: #2a2a2e; --popover-foreground: #f1eef4;
  --primary: #d6378a; --primary-foreground: #ffffff;
  --secondary: #2d2d32; --secondary-foreground: #f1eef4;
  --muted: #2d2d32; --muted-foreground: #a9a5b4;
  --accent: #35353b; --accent-foreground: #f1eef4;
  --destructive: #ff5d5d;
  --border: rgb(255 255 255 / 0.08); --input: rgb(255 255 255 / 0.15);
  --ring: #7d85dc;
  --sidebar: #18181b; --sidebar-foreground: #f1eef4;
  --sidebar-primary: #d6378a; --sidebar-primary-foreground: #ffffff;
  --sidebar-accent: rgb(98 106 178 / 0.22); --sidebar-accent-foreground: #f1eef4;
  --sidebar-border: rgb(255 255 255 / 0.07); --sidebar-ring: #7d85dc;
  --x2-amber: #e2479c; --x2-cyan: #8a92e6; --x2-pink: #ff5d5d; --x2-lime: #5cb833;
}
/* listes déroulantes ajoutées (x2-select) : rendu natif de WebKitGTK (thème GTK) remplacé, lisible dans tous les thèmes */
html { color-scheme: dark; }
html[data-x2theme="astro"] { color-scheme: light; }
select.x2-select {
  -webkit-appearance: none; appearance: none; cursor: pointer;
  color-scheme: inherit !important;
  background-color: var(--secondary) !important; color: var(--foreground) !important;
  border: 1px solid var(--input) !important; border-radius: 0.5rem;
  padding-right: 1.9rem !important; line-height: 1.25;
  background-image: linear-gradient(45deg, transparent 50%, var(--muted-foreground) 50%), linear-gradient(135deg, var(--muted-foreground) 50%, transparent 50%) !important;
  background-position: calc(100% - 0.95rem) 52%, calc(100% - 0.62rem) 52%;
  background-size: 0.33rem 0.33rem, 0.33rem 0.33rem; background-repeat: no-repeat;
}
select.x2-select:hover:not(:disabled) { border-color: color-mix(in oklab, var(--foreground) 30%, transparent) !important; }
select.x2-select:focus-visible { outline: 2px solid var(--ring); outline-offset: 1px; }
input.x2-field, button.x2-field {
  color-scheme: inherit !important;
  background-color: var(--secondary) !important; color: var(--foreground) !important;
  border: 1px solid var(--input) !important;
}
input.x2-field::placeholder { color: var(--muted-foreground); opacity: 0.8; }
button.x2-field:hover:not(:disabled) { background-color: var(--accent) !important; }
select.x2-select option { background-color: var(--popover); color: var(--popover-foreground); }
/* Egret II : bande magenta en haut (les filets roses du panneau) et damier en losanges discret */
html[data-x2theme="egret"] body { background-image: linear-gradient(#d6378a, #d6378a), repeating-conic-gradient(from 45deg, rgb(255 255 255 / 0.03) 0 25%, transparent 0 50%);
  background-size: 100% 3px, 12px 12px; background-repeat: no-repeat, repeat; }
/* Astro City : bande bleue Sega en haut ; voiles blancs (survol, fonds légers) passés en bleu nuit */
html[data-x2theme="astro"] body { background-image: linear-gradient(90deg, #1d55c9, #0b8bd6); background-size: 100% 3px; background-repeat: no-repeat; }
html[data-x2theme="astro"] .bg-white\\/5, html[data-x2theme="astro"] .hover\\:bg-white\\/5:hover { background-color: rgb(23 32 64 / 0.06); }
html[data-x2theme="astro"] .bg-white\\/\\[0\\.03\\], html[data-x2theme="astro"] .hover\\:bg-white\\/\\[0\\.03\\]:hover { background-color: rgb(23 32 64 / 0.04); }
html[data-x2theme="astro"] .bg-white\\/\\[0\\.06\\] { background-color: rgb(23 32 64 / 0.07); }
html[data-x2theme="astro"] .bg-white\\/\\[0\\.1\\], html[data-x2theme="astro"] .hover\\:bg-white\\/\\[0\\.1\\]:hover,
html[data-x2theme="astro"] .aria-expanded\\:bg-white\\/\\[0\\.1\\][aria-expanded=true] { background-color: rgb(23 32 64 / 0.11); }
html[data-x2theme="astro"] [data-pad] [data-brandbar] :focus { background-color: rgb(23 32 64 / 0.10); }
/* cartes de jeu : texte posé sur la jaquette assombrie, on y garde des couleurs sombres */
html[data-x2theme="astro"] [data-card] { --foreground: #f3f0e6; --secondary: #1c2440; --secondary-foreground: #f3f0e6; --muted-foreground: #c9c4b4; --accent: #26304f; --accent-foreground: #f3f0e6; --border: rgb(255 255 255 / 0.10); --input: rgb(255 255 255 / 0.16); }
html[data-x2theme="astro"] .surface { background-color: color-mix(in oklab, var(--card) 88%, transparent); }
html[data-x2theme="astro"] ::-webkit-scrollbar-thumb { background-color: rgb(23 32 64 / 0.25); }
`;
  const apply = (id) => {
    const root = document.documentElement;
    if (id) root.dataset.x2theme = id; else delete root.dataset.x2theme;
    document.dispatchEvent(new Event("x2theme")); // schéma du stick : panneau du thème
    let st = document.getElementById("x2-theme-css");
    if (!st) { st = document.createElement("style"); st.id = "x2-theme-css"; st.textContent = CSS + VEWCSS + RULES; (document.head || root).append(st); }
  };
  const load = () => { try { const v = localStorage.getItem(KEY) || ""; return THEMES.some(([k]) => k === v) ? v : ""; } catch (e) { return ""; } };
  apply(load());
  const el = (tag, cls, txt) => { const e = document.createElement(tag); if (cls) e.className = cls; if (txt) e.textContent = txt; return e; };
  // ligne « Thème » sous « Langue », dans la section Launcher de la page À propos
  const place = () => {
    if (document.querySelector("[data-x2themerow]")) return;
    const lab = [...document.querySelectorAll("div.text-sm.font-medium")].find((e) => /^(langue|language)$/i.test(e.textContent.trim()));
    const langRow = lab && lab.closest(".sm\\:justify-between");
    if (!langRow) return;
    const row = el("div", "flex flex-col items-stretch gap-3 px-5 py-3.5 sm:flex-row sm:items-center sm:justify-between sm:gap-6");
    row.dataset.x2themerow = "1";
    const txt = el("div", "min-w-0");
    txt.append(el("div", "text-sm font-medium", "Thème"),
      el("div", "mt-0.5 text-xs leading-relaxed text-muted-foreground", "Couleurs du launcher, d'après les bornes d'arcade."));
    const ctl = el("div", "flex min-w-0 shrink-0 flex-wrap items-center gap-2");
    const sel = el("select", "x2-select rounded-lg px-3 py-2 text-sm");
    sel.style.cssText = "min-width:14rem;height:2.25rem";
    for (const [k, t] of THEMES) { const o = el("option", "", t); o.value = k; sel.append(o); }
    sel.value = load();
    sel.addEventListener("change", () => { try { localStorage.setItem(KEY, sel.value); } catch (e) {} apply(sel.value); });
    ctl.append(sel);
    row.append(txt, ctl);
    langRow.after(row);
  };
  let pending = false;
  new MutationObserver(() => {
    if (!document.getElementById("x2-theme-css") && document.head) apply(load()); // <head> remplacé
    if (!pending) { pending = true; requestAnimationFrame(() => { pending = false; place(); }); }
  }).observe(document.documentElement, { childList: true, subtree: true });
  place();
})();
