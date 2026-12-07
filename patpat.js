/* Pat Pat Satellite: the interactive parts of the page. No libraries.
   - Eyes: a line-by-line port of satellite/src/eyes.c, so the faces here are the faces on the OLED.
   - Simulator: pointing_step() from satellite/src/pointing.c, ported, steering a model of the satellite on its bearing.
   - Wing demo: the hill-climb from satellite/src/wings.c on a model solar wing.
   The plant models (bearing friction, sensor response, lamp) are assumptions, not measurements. */
(function () {
  'use strict';
  var $ = function (s, r) { return (r || document).querySelector(s); };
  var $$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };
  var clamp = function (v, lo, hi) { return v < lo ? lo : v > hi ? hi : v; };
  var reduced = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  /* =============================== EYES (port of eyes.c) =============================== */
  var MOODS = ['idle', 'search', 'turn', 'happy', 'worried', 'startled', 'tired', 'fault'];
  var W = 128, H = 64, EYE_W = 36, EYE_H = 40, EYE_R = 10, EYE_GAP = 14, GAZE_PIXELS = 16, EASE_MS = 100, BLINK_MS = 150;

  function Eyes(canvas) {
    this.cv = canvas; this.cx = canvas.getContext('2d');
    this.img = this.cx.createImageData(W, H);
    this.f = new Uint8Array(W * H);
    this.started = false; this.now = [{}, {}];
    this.mood = 'idle'; this.gaze = 0;
  }
  Eyes.prototype.rand = function () { this.seed = (Math.imul(this.seed, 1664525) + 1013904223) >>> 0; return this.seed >>> 8; };
  Eyes.prototype.between = function (lo, hi) { return lo + (hi - lo) * (this.rand() & 0xffff) / 65535; };
  Eyes.prototype.px = function (x, y, on) { if (x < 0 || x >= W || y < 0 || y >= H) return; this.f[x + y * W] = on ? 1 : 0; };
  Eyes.prototype.box = function (x0, y0, w, h, r, on) {
    if (w <= 0 || h <= 0) return;
    if (r > (w >> 1)) r = w >> 1; if (r > (h >> 1)) r = h >> 1;
    for (var y = 0; y < h; y++) {
      var inset = 0, fe = y < r ? r - y : (y >= h - r ? y - (h - r) + 1 : 0);
      if (fe > 0) inset = r - Math.floor(Math.sqrt(r * r - fe * fe));
      for (var x = inset; x < w - inset; x++) this.px(x0 + x, y0 + y, on);
    }
  };
  Eyes.prototype.disc = function (cx, cy, r, on) {
    for (var dy = -r; dy <= r; dy++) for (var dx = -r; dx <= r; dx++) if (dx * dx + dy * dy <= r * r + r) this.px(cx + dx, cy + dy, on);
  };
  Eyes.prototype.line = function (x0, y0, x1, y1, t, on) {
    var steps = Math.max(Math.abs(x1 - x0), Math.abs(y1 - y0)) || 1;
    for (var i = 0; i <= steps; i++) {
      var x = x0 + Math.trunc((x1 - x0) * i / steps), y = y0 + Math.trunc((y1 - y0) * i / steps);
      for (var dy = -(t >> 1); dy <= (t >> 1); dy++) for (var dx = -(t >> 1); dx <= (t >> 1); dx++) this.px(x + dx, y + dy, on);
    }
  };
  function home(side) { return W / 2 + (side ? 1 : -1) * (EYE_W + EYE_GAP) / 2; }
  Eyes.prototype.drawEye = function (side, s, squeeze) {
    var cx = home(side) + s.x, cy = H / 2 + s.y;
    var h = s.h * (1 - squeeze) + 3 * squeeze;
    var x0 = Math.round(cx - s.w / 2), y0 = Math.round(cy - h / 2), w = Math.round(s.w), hh = Math.round(h);
    this.box(x0, y0, w, hh, Math.round(Math.min(s.r, h / 2)), true);
    var cut = Math.round(s.lid * hh * 0.5);
    if (cut > 0) this.box(x0 - 1, y0 - 1, w + 2, cut + 1, 0, false);
    if (s.slant > 0.02) for (var i = 0; i < w; i++) {
      var t = side ? i / w : 1 - i / w, depth = Math.round(s.slant * hh * 0.6 * t);
      for (var y = 0; y < depth; y++) this.px(x0 + i, y0 + y, false);
    }
    if (s.smile > 0.02) { var r = Math.round(s.w * 0.9); this.disc(Math.round(cx), Math.round(cy + h / 2 + r - s.smile * h * 0.62), r, false); }
  };
  Eyes.prototype.targets = function (mood, gaze, ms) {
    var gy = 0, t = [];
    if (mood === 'search') gaze = Math.sin(ms * 0.0022);
    else if (mood === 'idle' || mood === 'tired') {
      if (ms - this.nextGlance >= 0) {
        var centre = this.rand() % 3 === 0;
        this.gx = centre ? 0 : this.between(-1, 1); this.gy = centre ? 0 : this.between(-6, 6);
        this.nextGlance = ms + this.between(1500, 4000);
      }
      gaze = this.gx; gy = this.gy;
    }
    gaze = clamp(gaze, -1, 1);
    for (var side = 0; side < 2; side++) {
      var s = { x: gaze * GAZE_PIXELS, y: gy, w: EYE_W, h: EYE_H, r: EYE_R, lid: 0, slant: 0, smile: 0 };
      var toward = side ? gaze : -gaze;
      if (mood !== 'happy' && mood !== 'startled') { s.h += 6 * Math.max(toward, 0) - 4 * Math.max(-toward, 0); s.w += 3 * Math.max(toward, 0); }
      if (mood === 'turn') s.h += 2;
      else if (mood === 'happy') s.smile = 1;
      else if (mood === 'worried') { s.slant = 0.8; s.h -= 4; }
      else if (mood === 'startled') { s.w = 44; s.h = 50; s.r = 18; }
      else if (mood === 'tired') { s.lid = 1; s.y += 4; }
      t.push(s);
    }
    return t;
  };
  Eyes.prototype.blink = function (ms, mood) {
    if (mood === 'startled') return 0;
    if (ms - this.nextBlink >= 0) { this.blinkStart = ms; this.dbl = (this.rand() & 3) === 0; this.nextBlink = ms + this.between(2500, 5500); }
    var t = ms - this.blinkStart;
    if (this.dbl && t >= BLINK_MS + 90 && t < 2 * BLINK_MS + 90) t -= BLINK_MS + 90;
    if (t >= BLINK_MS) return 0;
    var half = BLINK_MS / 2; return 1 - Math.abs(t - half) / half;
  };
  Eyes.prototype.draw = function (ms) {
    var mood = this.mood; this.f.fill(0);
    if (!this.started) { this.seed = 2026; this.nextBlink = ms + 2000; this.blinkStart = ms - 10000; this.nextGlance = ms + 1500; this.gx = this.gy = 0; }
    var tg = this.targets(mood, this.gaze, ms);
    if (!this.started) { this.now = [Object.assign({}, tg[0]), Object.assign({}, tg[1])]; this.started = true; }
    else {
      var dt = Math.min(500, ms - this.last), k = 1 - Math.exp(-dt / EASE_MS);
      for (var s = 0; s < 2; s++) for (var key in tg[s]) this.now[s][key] += (tg[s][key] - this.now[s][key]) * k;
    }
    this.last = ms;
    if (mood === 'fault') {
      var self = this;
      [0, 1].forEach(function (sd) { var cx = Math.trunc(home(sd)), cy = H / 2; self.line(cx - 13, cy - 13, cx + 13, cy + 13, 5, true); self.line(cx + 13, cy - 13, cx - 13, cy + 13, 5, true); });
    } else {
      var sq = this.blink(ms, mood); this.drawEye(0, this.now[0], sq); this.drawEye(1, this.now[1], sq);
    }
    var d = this.img.data;
    for (var i = 0; i < W * H; i++) { var on = this.f[i]; d[i * 4] = on ? 236 : 0; d[i * 4 + 1] = on ? 246 : 0; d[i * 4 + 2] = on ? 255 : 0; d[i * 4 + 3] = 255; }
    this.cx.putImageData(this.img, 0, 0);
  };

  var allEyes = [];
  function makeEyes(cv) { cv.width = W; cv.height = H; var e = new Eyes(cv); allEyes.push(e); return e; }
  function eyesLoop(t) { allEyes.forEach(function (e) { if (e.visible !== false) e.draw(t); }); requestAnimationFrame(eyesLoop); }
  requestAnimationFrame(eyesLoop);
  if ('IntersectionObserver' in window) {
    var io = new IntersectionObserver(function (ents) { ents.forEach(function (en) { allEyes.forEach(function (e) { if (e.cv === en.target) e.visible = en.isIntersecting; }); }); });
    setTimeout(function () { allEyes.forEach(function (e) { io.observe(e.cv); }); }, 0);
  }

  /* ---- hero: pat the satellite ---- */
  var heroCv = $('#hero-eyes');
  if (heroCv) {
    var hero = makeEyes(heroCv), patTimer = null, pats = 0, cnt = $('#pat-count');
    function pat(ev) {
      hero.mood = 'happy'; pats++; if (cnt) cnt.textContent = pats;
      clearTimeout(patTimer); patTimer = setTimeout(function () { hero.mood = pats > 9 ? 'startled' : 'idle'; if (pats > 9) setTimeout(function () { hero.mood = 'idle'; pats = 0; }, 1500); }, 1400);
      var box = $('#hero-hearts'); if (!box || reduced) return;
      var h = document.createElement('span'); h.className = 'heart'; h.textContent = '♥';
      var r = heroCv.getBoundingClientRect(), br = box.getBoundingClientRect();
      var x = ev && ev.clientX ? ev.clientX - br.left : r.width / 2, y = ev && ev.clientY ? ev.clientY - br.top : r.height / 2;
      h.style.left = (x - 8) + 'px'; h.style.top = (y - 14) + 'px'; box.appendChild(h); setTimeout(function () { h.remove(); }, 1300);
    }
    heroCv.addEventListener('click', pat);
    var pb = $('#pat-btn'); if (pb) pb.addEventListener('click', function () { pat(); });
    heroCv.addEventListener('mousemove', function (e) { if (hero.mood === 'happy') return; var r = heroCv.getBoundingClientRect(); hero.mood = 'turn'; hero.gaze = clamp(((e.clientX - r.left) / r.width - 0.5) * 2.4, -1, 1); });
    heroCv.addEventListener('mouseleave', function () { if (hero.mood === 'turn') hero.mood = 'idle'; });
  }

  /* ---- mood explorer ---- */
  var moodCv = $('#mood-eyes');
  if (moodCv) {
    var me = makeEyes(moodCv), note = $('#mood-note'), gs = $('#mood-gaze');
    var NOTES = {
      idle: 'idle: resting, not pointing. Glances somewhere new every 1.5 to 4 s.',
      search: 'search: pointing is on but no sensor sees the lamp. Eyes sweep side to side.',
      turn: 'turn: turning toward the light. The gaze follows the sun estimate, and the eye on that side grows.',
      happy: 'happy: locked on, within 1.5° of the lamp. The smile is a dark disc pushed up from under each eye.',
      worried: 'worried: still searching after 10 s (WORRIED_AFTER_MS). The lids slope to the outer corners.',
      startled: 'startled: wheel over 1500 rpm (STARTLED_RPM). Big round eyes, and it is too surprised to blink.',
      tired: 'tired: battery low. A flat lid cuts off the top half.',
      fault: 'fault: the motor shut itself off (encoder lost, stall, over-speed...). Crosses, with no easing, so it looks sudden.'
    };
    $$('#moodbar button').forEach(function (b) {
      b.addEventListener('click', function () {
        me.mood = b.dataset.mood; $$('#moodbar button').forEach(function (x) { x.setAttribute('aria-pressed', x === b ? 'true' : 'false'); });
        note.textContent = NOTES[me.mood];
      });
    });
    if (gs) gs.addEventListener('input', function () { me.gaze = +gs.value; $('#mood-gaze-out').textContent = (+gs.value).toFixed(2); });
  }

  /* =============================== SUN SENSOR WIDGET =============================== */
  // BH1750s face 45° left and right of the nose, the third faces backwards. Response modelled as cosine.
  function sunEstimate(L, R, rear, dark) {
    var front = Math.max(L, R);
    if (Math.max(front, rear) < dark) return { view: 'none', err: 0 };
    var room = Math.min(rear, L, R);
    return { view: rear > front ? 'behind' : 'ahead', err: Math.atan2(L - R, (L - room) + (R - room)) };
  }
  function lux(alpha, normal, lamp, room) { return lamp * Math.max(0, Math.cos(alpha - normal)) + room; }
  var D2R = Math.PI / 180, R2D = 180 / Math.PI;
  function wrap(a) { while (a > Math.PI) a -= 2 * Math.PI; while (a < -Math.PI) a += 2 * Math.PI; return a; }

  var sunCv = $('#sun-cv');
  if (sunCv) {
    var sa = $('#sun-angle'), sr = $('#sun-room'), sx = sunCv.getContext('2d');
    function drawSun() {
      var a = +sa.value * D2R, room = +sr.value, lamp = 1000;
      $('#sun-angle-out').textContent = (+sa.value).toFixed(0) + '°'; $('#sun-room-out').textContent = room + ' lx';
      var L = lux(a, 45 * D2R, lamp, room), R = lux(a, -45 * D2R, lamp, room), B = lux(a, Math.PI, lamp, room);
      var est = sunEstimate(L, R, B, 80);
      var w = sunCv.width, h = sunCv.height; sx.clearRect(0, 0, w, h);
      // top view
      var cx = 150, cy = h / 2, rad = 96;
      sx.strokeStyle = '#000'; sx.lineWidth = 1; sx.setLineDash([3, 3]); sx.beginPath(); sx.arc(cx, cy, rad, 0, 7); sx.stroke(); sx.setLineDash([]);
      // satellite (nose up = 0°, positive angle = to the left, anticlockwise)
      sx.save(); sx.translate(cx, cy);
      sx.fillStyle = '#fff'; sx.fillRect(-34, -34, 68, 68); sx.strokeRect(-34.5, -34.5, 69, 69);
      sx.fillStyle = '#000'; sx.fillRect(-14, -30, 9, 9); sx.fillRect(5, -30, 9, 9); // eyes on the front face
      sx.font = '10px Monaco, monospace'; sx.textAlign = 'center'; sx.fillText('front', 0, -40);
      [[45, L, 'L'], [-45, R, 'R'], [180, B, 'rear']].forEach(function (s) {
        var ang = -Math.PI / 2 - s[0] * D2R, k = clamp((s[1] - room) / lamp, 0, 1);
        var px = Math.cos(ang) * 44, py = Math.sin(ang) * 44;
        sx.fillStyle = 'rgba(242,182,50,' + (0.15 + 0.85 * k) + ')'; sx.beginPath(); sx.arc(px, py, 9, 0, 7); sx.fill(); sx.stroke();
        sx.fillStyle = '#000'; sx.fillText(s[2], px * 1.42, py * 1.42 + 3);
      });
      sx.restore();
      // sun
      var sang = -Math.PI / 2 - a, sxp = cx + Math.cos(sang) * rad, syp = cy + Math.sin(sang) * rad;
      sx.fillStyle = '#f2b632'; sx.beginPath(); sx.arc(sxp, syp, 11, 0, 7); sx.fill(); sx.stroke();
      for (var i = 0; i < 8; i++) { var q = i * Math.PI / 4; sx.beginPath(); sx.moveTo(sxp + Math.cos(q) * 14, syp + Math.sin(q) * 14); sx.lineTo(sxp + Math.cos(q) * 19, syp + Math.sin(q) * 19); sx.stroke(); }
      // estimate arrow
      if (est.view === 'ahead') {
        var ea = -Math.PI / 2 - est.err; sx.strokeStyle = '#d9403f'; sx.lineWidth = 2; sx.beginPath(); sx.moveTo(cx, cy); sx.lineTo(cx + Math.cos(ea) * (rad - 18), cy + Math.sin(ea) * (rad - 18)); sx.stroke(); sx.lineWidth = 1; sx.strokeStyle = '#000';
      }
      // bars
      var bx = 300, bw = w - bx - 20; sx.font = '11px Monaco, monospace'; sx.textAlign = 'left';
      [['left  (0x5C)', L], ['right (0x23)', R], ['rear  (0x23)', B]].forEach(function (b, i) {
        var y = 26 + i * 40; sx.fillStyle = '#000'; sx.fillText(b[0] + '  ' + b[1].toFixed(0) + ' lx', bx, y);
        sx.strokeRect(bx + .5, y + 5.5, bw, 14); sx.fillStyle = '#f2b632'; sx.fillRect(bx + 1, y + 6, (bw - 1) * clamp(b[1] / (lamp + 300), 0, 1), 13);
      });
      var errTxt = est.view === 'ahead' ? (est.err * R2D).toFixed(1) + '°' : est.view === 'behind' ? 'behind: spin round' : 'dark: search';
      $('#sun-est').textContent = errTxt;
      $('#sun-true').textContent = (wrap(a) * R2D).toFixed(1) + '°';
      var e = est.view === 'ahead' ? Math.abs(wrap(a) * R2D - est.err * R2D) : null;
      $('#sun-gap').textContent = e === null ? '—' : e.toFixed(1) + '°';
      $('#sun-gap').parentNode.classList.toggle('hot', e !== null && e > 3);
    }
    sa.addEventListener('input', drawSun); sr.addEventListener('input', drawSun); drawSun();
  }

  /* =============================== MOMENTUM WIDGET =============================== */
  var mr = $('#mom-rate');
  if (mr) {
    var IB = 1.24e-3, IW = 1.71e-4, mi = $('#mom-ib');
    function mom() {
      var r = +mr.value * D2R, ib = +mi.value * 1e-3, ratio = ib / IW, ww = r * ratio, rpm = ww * 60 / (2 * Math.PI);
      $('#mom-rate-out').textContent = (+mr.value).toFixed(0) + '°/s'; $('#mom-ib-out').textContent = (+mi.value).toFixed(2);
      $('#mom-ratio').textContent = ratio.toFixed(1) + ' : 1'; $('#mom-rpm').textContent = rpm.toFixed(0) + ' rpm';
      $('#mom-max').textContent = (2000 * 2 * Math.PI / 60 / ratio * R2D).toFixed(0) + '°/s';
      $('#mom-rpm').parentNode.classList.toggle('hot', rpm > 2000);
    }
    mr.addEventListener('input', mom); mi.addEventListener('input', mom); mom();
  }

  /* =============================== POINTING SIMULATOR =============================== */
  var simCv = $('#sim-cv');
  if (simCv) {
    var CFG = { kp_angle: 1.5, kp_rate: 5.0, ki_rate: 2.0, max_rate: 0.6, search_rate: 0.4, lock_enter: 1.5 * D2R, lock_leave: 3 * D2R,
      wheel_limit: 2000 * 2 * Math.PI / 60, bleed_rate: 20, dark_lux: 80, body_inertia: 1.24e-3, wheel_inertia: 1.71e-4 };
    var STUCK_RATE = 0.03, STUCK_RAMP = 16, LET_GO_S = 0.03, BLEED_START = 3, BLEED_MIN = 1, BLEED_GROW = 2, UNLOAD_START = 0.95, UNLOAD_STOP = 0.4, MAX_PUSH = 8;
    var sgn = function (v) { return v < 0 ? -1 : 1; };
    var P, B; // pointing state, plant state
    function reset() {
      P = { state: 'SEARCH', sun: { view: 'none', err: 0 }, wheel_cmd: 0, rate_cmd: 0, integ: 0, search_dir: 1, bleed: BLEED_START, searchSince: 0 };
      B = { phi: 0.9, w: 0, ww: 0, stuck: true, t: 0, hist: [] };
    }
    reset();
    function chooseRate() {
      var size = Math.abs(P.sun.err), wheel = Math.abs(P.wheel_cmd);
      if (P.state === 'UNLOAD' && wheel > UNLOAD_STOP * CFG.wheel_limit) return 0;
      if (P.sun.view === 'ahead') {
        if (P.state === 'LOCKED' && size < CFG.lock_leave) return 0;
        if (size < CFG.lock_enter) { P.state = 'LOCKED'; return 0; }
        P.state = 'TURN'; return clamp(CFG.kp_angle * P.sun.err, -CFG.max_rate, CFG.max_rate);
      }
      P.state = 'SEARCH';
      if (P.sun.view === 'behind') P.search_dir = sgn(P.sun.err);
      if (P.wheel_cmd > 0.9 * CFG.wheel_limit) P.search_dir = 1;
      if (P.wheel_cmd < -0.9 * CFG.wheel_limit) P.search_dir = -1;
      return P.search_dir * CFG.search_rate;
    }
    function bleed(gyro, dt) {
      P.integ = 0;
      if (Math.abs(gyro) > STUCK_RATE) P.bleed = Math.max(P.bleed * 0.9, BLEED_MIN); else P.bleed = clamp(P.bleed + BLEED_GROW * dt, 0, CFG.bleed_rate);
      var step = P.bleed * dt; P.wheel_cmd -= clamp(P.wheel_cmd, -step, step);
    }
    function pointingStep(L, R, rear, gyro, dt) {
      P.sun = sunEstimate(L, R, rear, CFG.dark_lux);
      P.rate_cmd = chooseRate();
      if (P.state === 'TURN' && Math.abs(P.wheel_cmd) > UNLOAD_START * CFG.wheel_limit) { P.state = 'UNLOAD'; P.rate_cmd = 0; }
      if (P.state === 'LOCKED' || P.state === 'UNLOAD') { bleed(gyro, dt); return P.wheel_cmd; }
      var re = P.rate_cmd - gyro, stuck = Math.abs(gyro) < STUCK_RATE;
      var growth = stuck ? STUCK_RAMP * sgn(P.rate_cmd) : CFG.ki_rate * re;
      P.integ = clamp(P.integ + growth * dt, -MAX_PUSH, MAX_PUSH);
      if (gyro * P.rate_cmd > 0 && Math.abs(gyro) > Math.abs(P.rate_cmd)) P.integ *= 1 - dt / LET_GO_S;
      var torque = CFG.body_inertia * (CFG.kp_rate * re + P.integ);
      P.wheel_cmd -= torque / CFG.wheel_inertia * dt;
      P.wheel_cmd = clamp(P.wheel_cmd, -CFG.wheel_limit, CFG.wheel_limit);
      return P.wheel_cmd;
    }
    var U = { sunAng: -1.2, lampOn: true, room: 40, seals: false, running: true, speed: 1, pointing: true };
    var simEyes = makeEyes($('#sim-eyes'));
    var KT = 60 / (2 * Math.PI * 260), TMAX = 2.0 * KT; // motor torque constant from 260 KV, 2 A limit
    function frictionC() { return U.seals ? 4.0e-3 : 0.6e-3; } // N m: sealed 608 pair (assumed 4 mN m) vs seals out
    var gyroBias = 0, noise = function (s) { return (Math.random() + Math.random() + Math.random() - 1.5) * s; };

    function physics(dt, cmd) {
      // wheel speed loop (1 kHz PI on the real board): first-order follow, torque-limited
      var tm = clamp(CFG.wheel_inertia * 40 * (cmd - B.ww), -TMAX, TMAX);
      B.ww += tm / CFG.wheel_inertia * dt;
      var tb = -tm, fc = frictionC(), visc = 2e-5 * B.w;
      if (B.stuck) { if (Math.abs(tb) > fc * 1.25) { B.stuck = false; } else { B.w = 0; return; } }
      var acc = (tb - sgn(B.w) * fc - visc) / CFG.body_inertia, nw = B.w + acc * dt;
      if (B.w !== 0 && sgn(nw) !== sgn(B.w) && Math.abs(tb) < fc) { B.w = 0; B.stuck = true; } else B.w = nw;
      B.phi = wrap(B.phi + B.w * dt);
    }
    var acc100 = 0;
    function step(dt) {
      // 1 kHz plant, 100 Hz pointing like POINT_HZ
      for (var i = 0; i < Math.round(dt * 1000); i++) {
        acc100 += 0.001;
        if (acc100 >= 0.01) {
          acc100 -= 0.01;
          var a = wrap(U.sunAng - B.phi), lamp = U.lampOn ? 1500 : 0, room = U.room;
          var L = lux(a, 45 * D2R, lamp, room) + noise(2), R = lux(a, -45 * D2R, lamp, room) + noise(2), rear = lux(a, Math.PI, lamp, room) + noise(2);
          var gyro = B.w + gyroBias + noise(0.004);
          if (U.pointing) pointingStep(L, R, rear, gyro, 0.01); else { P.state = 'IDLE'; P.wheel_cmd = 0; }
        }
        physics(0.001, P.wheel_cmd);
        B.t += 0.001;
      }
      var err = wrap(U.sunAng - B.phi) * R2D;
      B.hist.push([B.t, err, B.ww * 60 / (2 * Math.PI)]);
      while (B.hist.length && B.t - B.hist[0][0] > 20) B.hist.shift();
    }

    // mood like main.c picks it
    function mood(nowMs) {
      var rpm = Math.abs(B.ww * 60 / (2 * Math.PI));
      if (!U.pointing) return 'idle';
      if (rpm > 1500) return 'startled';
      if (P.state === 'SEARCH') { if (!P.searchSince) P.searchSince = nowMs; return nowMs - P.searchSince > 10000 ? 'worried' : 'search'; }
      P.searchSince = 0;
      if (P.state === 'LOCKED') return 'happy';
      return 'turn';
    }

    var cx = simCv.getContext('2d'), plot = $('#sim-plot'), px = plot.getContext('2d');
    var wheelVis = 0;
    function drawStage() {
      var w = simCv.width, h = simCv.height, c = cx, mx = w / 2, my = h / 2, RR = Math.min(w, h) / 2 - 34;
      c.clearRect(0, 0, w, h);
      // desk dither
      c.fillStyle = '#fff'; c.fillRect(0, 0, w, h);
      // lamp track
      c.setLineDash([4, 4]); c.strokeStyle = '#000'; c.beginPath(); c.arc(mx, my, RR, 0, 7); c.stroke(); c.setLineDash([]);
      c.font = '11px Monaco, monospace'; c.fillStyle = '#555'; c.textAlign = 'center';
      c.fillText('drag the lamp around the track', mx, h - 8);
      // light rays toward the satellite
      var sang = -Math.PI / 2 - U.sunAng, lx = mx + Math.cos(sang) * RR, ly = my + Math.sin(sang) * RR;
      if (U.lampOn) {
        var g = c.createRadialGradient(lx, ly, 4, lx, ly, RR * 1.3); g.addColorStop(0, 'rgba(242,182,50,.55)'); g.addColorStop(1, 'rgba(242,182,50,0)');
        c.fillStyle = g; c.beginPath(); c.arc(lx, ly, RR * 1.3, 0, 7); c.fill();
      }
      // satellite body, top view
      c.save(); c.translate(mx, my); c.rotate(-B.phi);
      c.fillStyle = '#fff'; c.strokeStyle = '#000'; c.lineWidth = 1;
      // wings (solar wings on servos, left/right)
      c.fillStyle = '#3b2a4f'; c.fillRect(-92, -14, 40, 28); c.fillRect(52, -14, 40, 28); c.strokeRect(-92.5, -14.5, 40, 28); c.strokeRect(52.5, -14.5, 40, 28);
      c.fillStyle = '#ddd'; c.fillRect(-52, -3, 8, 6); c.fillRect(44, -3, 8, 6);
      c.fillStyle = '#fff'; c.fillRect(-44, -44, 88, 88); c.strokeRect(-44.5, -44.5, 89, 89);
      c.fillStyle = '#000'; c.fillRect(-44, -44, 88, 4); // front frame
      // flywheel on top
      c.beginPath(); c.arc(0, 0, 30, 0, 7); c.fillStyle = '#e6e6e6'; c.fill(); c.stroke();
      c.save(); c.rotate(wheelVis); for (var i = 0; i < 3; i++) { c.rotate(2 * Math.PI / 3); c.fillStyle = '#000'; c.fillRect(-2, 6, 4, 22); }
      for (var j = 0; j < 10; j++) { var q = j * Math.PI / 5; c.beginPath(); c.arc(Math.cos(q) * 25, Math.sin(q) * 25, 2.2, 0, 7); c.fillStyle = '#555'; c.fill(); }
      c.restore();
      // sun sensors
      var a = wrap(U.sunAng - B.phi), lamp = U.lampOn ? 1500 : 0;
      [[45, -38, -38], [-45, 38, -38], [180, 0, 44]].forEach(function (s) {
        var k = clamp((lux(a, s[0] * D2R, lamp, 0)) / lamp || 0, 0, 1);
        c.fillStyle = 'rgba(242,182,50,' + (0.15 + 0.85 * k) + ')'; c.beginPath(); c.arc(s[1], s[2], 6, 0, 7); c.fill(); c.strokeStyle = '#000'; c.stroke();
      });
      // nose arrow
      c.beginPath(); c.moveTo(0, -56); c.lineTo(-6, -48); c.lineTo(6, -48); c.closePath(); c.fillStyle = '#d9403f'; c.fill();
      c.restore();
      // lamp
      c.fillStyle = U.lampOn ? '#f2b632' : '#fff'; c.beginPath(); c.arc(lx, ly, 15, 0, 7); c.fill(); c.strokeStyle = '#000'; c.lineWidth = 1.5; c.stroke(); c.lineWidth = 1;
      for (var r = 0; r < 8; r++) { var qq = r * Math.PI / 4; c.beginPath(); c.moveTo(lx + Math.cos(qq) * 19, ly + Math.sin(qq) * 19); c.lineTo(lx + Math.cos(qq) * 25, ly + Math.sin(qq) * 25); c.stroke(); }
      c.fillStyle = '#000'; c.font = '10px Monaco, monospace'; c.fillText(U.lampOn ? 'lamp' : 'off', lx, ly + 38);
    }
    function drawPlot() {
      var w = plot.width, h = plot.height, c = px, half = h / 2;
      c.fillStyle = '#fff'; c.fillRect(0, 0, w, h); c.strokeStyle = '#000'; c.font = '10px Monaco, monospace';
      c.strokeStyle = '#ccc'; c.beginPath(); c.moveTo(40, half / 2 + .5); c.lineTo(w, half / 2 + .5); c.moveTo(40, half + half / 2 + .5); c.lineTo(w, half + half / 2 + .5); c.stroke();
      c.strokeStyle = '#000'; c.beginPath(); c.moveTo(0, half + .5); c.lineTo(w, half + .5); c.stroke();
      c.fillStyle = '#000'; c.textAlign = 'left'; c.fillText('pointing error, ±180°', 44, 12); c.fillText('wheel speed, ±2000 rpm', 44, half + 12);
      c.textAlign = 'right'; c.fillText('0', 36, half / 2 + 4); c.fillText('0', 36, half + half / 2 + 4); c.fillText('−20 s', w - 4, h - 4);
      if (B.hist.length < 2) return;
      var t1 = B.hist[B.hist.length - 1][0], X = function (t) { return 40 + (w - 44) * (1 - (t1 - t) / 20); };
      function trace(idx, scale, y0, col) {
        c.strokeStyle = col; c.lineWidth = 1.5; c.beginPath();
        B.hist.forEach(function (p, i) { var y = y0 - clamp(p[idx] / scale, -1, 1) * (half / 2 - 6); if (i) c.lineTo(X(p[0]), y); else c.moveTo(X(p[0]), y); });
        c.stroke(); c.lineWidth = 1;
      }
      trace(1, 180, half / 2, '#d9403f'); trace(2, 2000, half + half / 2, '#2a9bd6');
      // lock band
      c.fillStyle = 'rgba(95,177,74,.25)'; var bh = 1.5 / 180 * (half / 2 - 6); c.fillRect(40, half / 2 - bh, w - 44, bh * 2);
    }
    var last = 0, nowMs = 0;
    function frame(t) {
      var dt = Math.min(0.25, (t - (last || t)) / 1000); last = t; // big steps are fine: the plant sub-steps at 1 kHz
      if (U.running && simVisible) {
        step(dt * U.speed); nowMs += dt * 1000 * U.speed;
        wheelVis += B.ww * dt * U.speed * 0.04; // drawn at 1/25 speed so it doesn't alias
        drawStage(); drawPlot();
        var errDeg = wrap(U.sunAng - B.phi) * R2D, rpm = B.ww * 60 / (2 * Math.PI);
        $('#ro-err').textContent = errDeg.toFixed(1) + '°'; $('#ro-rpm').textContent = rpm.toFixed(0);
        $('#ro-rate').textContent = (B.w * R2D).toFixed(1) + '°/s'; $('#ro-est').textContent = P.sun.view === 'ahead' ? (P.sun.err * R2D).toFixed(1) + '°' : P.sun.view;
        $('#ro-err').parentNode.classList.toggle('hot', P.state === 'LOCKED');
        $$('#sim-modes li').forEach(function (li) { li.classList.toggle('on', li.dataset.m === P.state); });
        simEyes.mood = mood(nowMs); simEyes.gaze = P.sun.view === 'ahead' ? clamp(P.sun.err / 0.8, -1, 1) : 0;
        $('#sim-mood').textContent = simEyes.mood;
        if (feed && nowMs - lastTel >= 200) { // a TEL line shaped like main.c's, from the simulated state
          lastTel = nowMs;
          var tel = { t: Math.round(nowMs), mode: U.pointing ? 'point' : 'idle', point: P.state.toLowerCase(), sun: +errDeg.toFixed(1),
            gyro: +B.w.toFixed(3), wheel: Math.round(rpm), cmd: Math.round(P.wheel_cmd * 60 / (2 * Math.PI)), mood: simEyes.mood };
          feedLines.push('TEL ' + JSON.stringify(tel)); if (feedLines.length > 8) feedLines.shift();
          feed.textContent = feedLines.join('\n');
        }
      }
      requestAnimationFrame(frame);
    }
    var feed = $('#sim-feed'), feedLines = [], lastTel = -1e9;
    window.PatPatSim = { U: U, step: step, state: function () { return { B: B, P: P }; } }; // for testing from the console
    var simVisible = true;
    if ('IntersectionObserver' in window) new IntersectionObserver(function (e) { simVisible = e[0].isIntersecting; }).observe(simCv);
    requestAnimationFrame(frame);

    // drag the lamp
    var dragging = false;
    function setLampFrom(e) {
      var r = simCv.getBoundingClientRect(), x = (e.clientX - r.left) / r.width * simCv.width - simCv.width / 2, y = (e.clientY - r.top) / r.height * simCv.height - simCv.height / 2;
      U.sunAng = wrap(-Math.atan2(y, x) - Math.PI / 2);
    }
    simCv.addEventListener('pointerdown', function (e) { dragging = true; simCv.classList.add('drag'); simCv.setPointerCapture(e.pointerId); setLampFrom(e); });
    simCv.addEventListener('pointermove', function (e) { if (dragging) setLampFrom(e); });
    simCv.addEventListener('pointerup', function () { dragging = false; simCv.classList.remove('drag'); });
    simCv.addEventListener('keydown', function (e) { if (e.key === 'ArrowLeft') U.sunAng = wrap(U.sunAng + 0.1); if (e.key === 'ArrowRight') U.sunAng = wrap(U.sunAng - 0.1); });

    $('#sim-lamp').addEventListener('change', function (e) { U.lampOn = e.target.checked; });
    $('#sim-seals').addEventListener('change', function (e) { U.seals = e.target.checked; });
    $('#sim-point').addEventListener('change', function (e) {
      U.pointing = e.target.checked;
      if (U.pointing) { var keep = B; reset(); B.phi = keep.phi; B.w = keep.w; B.ww = keep.ww; B.stuck = keep.stuck; P.wheel_cmd = keep.ww; }
    });
    $('#sim-room').addEventListener('input', function (e) { U.room = +e.target.value; $('#sim-room-out').textContent = U.room + ' lx'; });
    $('#sim-speed').addEventListener('change', function (e) { U.speed = +e.target.value; });
    $('#sim-pat').addEventListener('click', function () { B.stuck = false; B.w += (Math.random() < 0.5 ? -1 : 1) * (0.9 + Math.random() * 0.6); });
    $('#sim-jump').addEventListener('click', function () { U.sunAng = wrap(U.sunAng + Math.PI * (0.6 + Math.random() * 0.6)); });
    $('#sim-reset').addEventListener('click', function () { reset(); nowMs = 0; });
    $('#sim-pause').addEventListener('click', function (e) { U.running = !U.running; e.target.textContent = U.running ? 'Pause' : 'Run'; });
  }

  /* =============================== WING HILL-CLIMB DEMO =============================== */
  var wcv = $('#wing-cv');
  if (wcv) {
    var wc = wcv.getContext('2d'), wsun = $('#wing-sun');
    var WCFG = { limit: 85, sweepStep: 15, start: 6, min: 1, max: 12, noise: 0.01, dark: 5 };
    var wg, trail = [];
    function wreset() { wg = { state: 'SWEEP', angle: 0, sweep_i: -1, best: -1, bestDeg: 0, dir: 1, step: WCFG.start, have: false, last: 0 }; trail = []; }
    wreset();
    function power(deg) { var d = (deg - +wsun.value) * D2R; return 180 * Math.max(0, Math.cos(d)) * (1 + (Math.random() - 0.5) * 0.008); } // µW, model
    function wstep() {
      var p = power(wg.angle);
      if (wg.state === 'SWEEP') {
        if (wg.sweep_i >= 0 && p > wg.best) { wg.best = p; wg.bestDeg = wg.angle; }
        wg.sweep_i++;
        var next = -WCFG.limit + wg.sweep_i * WCFG.sweepStep; if (wg.sweep_i === 0) next = wg.angle;
        if (next > WCFG.limit) { wg.angle = wg.bestDeg; wg.state = 'TRACK'; wg.step = WCFG.start; wg.have = false; }
        else wg.angle = next;
      } else {
        if (!wg.have) wg.last = p;
        else if (p > wg.last * (1 + WCFG.noise)) { wg.last = p; wg.step = clamp(wg.step * 1.5, WCFG.min, WCFG.max); }
        else if (p < wg.last * (1 - WCFG.noise)) { wg.dir = -wg.dir; wg.step = clamp(wg.step * 0.5, WCFG.min, WCFG.max); wg.last = p; }
        else { if (p > wg.last) wg.last = p; wg.step = clamp(wg.step * 0.7, WCFG.min, WCFG.max); }
        wg.have = true;
        var n = wg.angle + wg.dir * wg.step;
        if (n > WCFG.limit || n < -WCFG.limit) { wg.dir = -wg.dir; n = clamp(wg.angle + wg.dir * wg.step, -WCFG.limit, WCFG.limit); }
        wg.angle = n;
      }
      trail.push(wg.angle); if (trail.length > 60) trail.shift();
    }
    function wdraw() {
      var w = wcv.width, h = wcv.height, c = wc, X = function (d) { return 30 + (d + 90) / 180 * (w - 50); }, Y = function (p) { return h - 26 - p / 200 * (h - 50); };
      c.fillStyle = '#fff'; c.fillRect(0, 0, w, h); c.strokeStyle = '#000'; c.font = '10px Monaco, monospace'; c.fillStyle = '#000';
      c.beginPath(); c.moveTo(30, h - 26.5); c.lineTo(w - 20, h - 26.5); c.stroke();
      c.textAlign = 'center'; [-85, -45, 0, 45, 85].forEach(function (d) { c.fillText(d + '°', X(d), h - 12); });
      c.textAlign = 'left'; c.fillText('wing power (model)', 34, 14);
      c.strokeStyle = '#8f4a9b'; c.lineWidth = 1.5; c.beginPath();
      for (var d = -85; d <= 85; d++) { var p = 180 * Math.max(0, Math.cos((d - +wsun.value) * D2R)); if (d === -85) c.moveTo(X(d), Y(p)); else c.lineTo(X(d), Y(p)); }
      c.stroke(); c.lineWidth = 1;
      trail.forEach(function (a, i) { c.fillStyle = 'rgba(0,0,0,' + (i / trail.length * 0.5) + ')'; c.fillRect(X(a) - 1.5, h - 34, 3, 6); });
      var pa = 180 * Math.max(0, Math.cos((wg.angle - +wsun.value) * D2R));
      c.fillStyle = '#f2b632'; c.beginPath(); c.arc(X(wg.angle), Y(pa), 6, 0, 7); c.fill(); c.strokeStyle = '#000'; c.stroke();
      $('#wing-state').textContent = wg.state.toLowerCase(); $('#wing-angle').textContent = wg.angle.toFixed(1) + '°';
      $('#wing-step').textContent = wg.state === 'TRACK' ? wg.step.toFixed(1) + '°' : '15° (sweep)';
      var loss = 1 - Math.max(0, Math.cos((wg.angle - +wsun.value) * D2R)); $('#wing-loss').textContent = (loss * 100).toFixed(2) + ' %';
    }
    var wt = 0, wvis = true;
    if ('IntersectionObserver' in window) new IntersectionObserver(function (e) { wvis = e[0].isIntersecting; }).observe(wcv);
    setInterval(function () { if (!wvis) return; wstep(); wdraw(); }, 400 / 2); // WING_PERIOD_S is 0.4 s; shown at 2x
    wsun.addEventListener('input', function () { $('#wing-sun-out').textContent = wsun.value + '°'; });
    $('#wing-reset').addEventListener('click', wreset);
    wdraw();
  }

  /* =============================== BLOCK DIAGRAM HOVER =============================== */
  $$('.blocks .node[data-links]').forEach(function (n) {
    var ids = n.dataset.links.split(' ');
    n.addEventListener('mouseenter', function () { n.classList.add('lit'); ids.forEach(function (id) { var t = document.getElementById(id); if (t) t.classList.add('lit'); }); });
    n.addEventListener('mouseleave', function () { $$('.blocks .node.lit').forEach(function (x) { x.classList.remove('lit'); }); });
  });

  /* =============================== FLIP (image with view buttons) =============================== */
  $$('.flip').forEach(function (f) {
    var img = $('img', f), a = $('a.zoom', f);
    $$('.flip-btns button', f).forEach(function (b) {
      b.addEventListener('click', function () {
        img.src = b.dataset.src; img.alt = b.dataset.alt; if (a) a.href = b.dataset.src;
        $$('.flip-btns button', f).forEach(function (x) { x.setAttribute('aria-pressed', x === b ? 'true' : 'false'); });
      });
    });
  });

  /* =============================== CODE VIEWER =============================== */
  var cv = $('.codeview');
  if (cv) {
    var pre = $('pre', cv), head = $('.src-head span', cv), lines = $('.src-head .lines', cv);
    var KW = /\b(static|const|void|int|float|bool|uint8_t|uint16_t|uint32_t|int16_t|int32_t|return|if|else|for|while|switch|case|break|default|struct|typedef|enum|true|false|volatile|unsigned|char|double|sizeof|do|continue|define|include)\b/g;
    function esc(s) { return s.replace(/&/g, '&amp;').replace(/</g, '&lt;'); }
    function hl(src) {
      // comments and strings first, then keywords and numbers in what's left
      var out = '', re = /(\/\/[^\n]*|\/\*[\s\S]*?\*\/|"(?:\\.|[^"\\])*")/g, i = 0, m;
      function code(s) { return esc(s).replace(KW, '<span class="k">$1</span>').replace(/\b(\d+\.?\d*f?|0x[0-9A-Fa-f]+)\b/g, '<span class="n">$1</span>'); }
      while ((m = re.exec(src))) { out += code(src.slice(i, m.index)); out += m[0][0] === '"' ? '<span class="s">' + esc(m[0]) + '</span>' : '<span class="c">' + esc(m[0]) + '</span>'; i = re.lastIndex; }
      return out + code(src.slice(i));
    }
    function open(b) {
      var t = document.getElementById(b.dataset.src); var src = t ? t.textContent.replace(/^\n/, '') : '';
      pre.innerHTML = hl(src); pre.scrollTop = 0; head.textContent = b.dataset.name; lines.textContent = src.split('\n').length + ' lines';
      $$('.files button', cv).forEach(function (x) { x.setAttribute('aria-pressed', x === b ? 'true' : 'false'); });
    }
    $$('.files button', cv).forEach(function (b) { b.addEventListener('click', function () { open(b); }); });
    var first = $('.files button', cv); if (first) open(first);
  }
  $$('pre.code.hl').forEach(function (p) { /* small snippets: leave plain */ });

  /* =============================== active menu item while scrolling =============================== */
  var navLinks = $$('.menubar nav a[href^="#"]');
  if (navLinks.length && 'IntersectionObserver' in window) {
    var secs = navLinks.map(function (a) { return document.getElementById(a.getAttribute('href').slice(1)); }).filter(Boolean);
    var so = new IntersectionObserver(function (ents) {
      ents.forEach(function (en) { if (en.isIntersecting) navLinks.forEach(function (a) { if (a.getAttribute('href') === '#' + en.target.id) a.setAttribute('aria-current', 'true'); else a.removeAttribute('aria-current'); }); });
    }, { rootMargin: '-30% 0px -60% 0px' });
    secs.forEach(function (s) { so.observe(s); });
  }
})();

// Ground station tour: a numbered pin and its line in the key light up together
(function () {
  var pins = document.querySelectorAll('#gs-annot .pin'); if (!pins.length) return;
  function show(n) {
    pins.forEach(function (p) { p.classList.toggle('on', p.dataset.n === n); });
    document.querySelectorAll('.annot-key li').forEach(function (li) { li.classList.toggle('on', li.dataset.n === n); });
  }
  pins.forEach(function (p) {
    p.addEventListener('mouseenter', function () { show(p.dataset.n); });
    p.addEventListener('focus', function () { show(p.dataset.n); });
    p.addEventListener('click', function () { show(p.dataset.n); });
  });
  document.querySelectorAll('.annot-key li').forEach(function (li) {
    li.addEventListener('mouseenter', function () { show(li.dataset.n); });
  });
})();
