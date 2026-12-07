/* Plots a `log on` CSV from the satellite (ms,mode,sun_deg,gyro,wheel_rpm,cmd_rpm,left,right,rear,wr_uw,wl_uw,wr_deg,wl_deg,vbat,body_deg).
   Everything stays in the browser. */
(function () {
  'use strict';
  var ta = document.getElementById('log-in'), cv = document.getElementById('log-cv');
  if (!ta || !cv) return;
  var c = cv.getContext('2d'), stats = document.getElementById('log-stats');

  function parse(text) {
    var rows = [], head = null;
    text.split(/\r?\n/).forEach(function (line) {
      line = line.trim(); if (!line) return;
      if (/^ms,/.test(line)) { head = line.split(','); return; }
      if (!/^\d/.test(line)) return; // skip status lines mixed into the capture
      var v = line.split(',').map(Number); if (v.length < 5 || v.some(isNaN)) return;
      rows.push(v);
    });
    head = head || 'ms,mode,sun_deg,gyro,wheel_rpm,cmd_rpm,left,right,rear,wr_uw,wl_uw,wr_deg,wl_deg,vbat,body_deg'.split(',');
    var col = function (n) { var i = head.indexOf(n); return rows.map(function (r) { return r[i]; }); };
    return { t: col('ms').map(function (m) { return m / 1000; }), sun: col('sun_deg'), rpm: col('wheel_rpm'), body: col('body_deg'), n: rows.length };
  }

  function plot(d) {
    var w = cv.width, h = cv.height, half = h / 2;
    c.fillStyle = '#fff'; c.fillRect(0, 0, w, h); c.strokeStyle = '#000'; c.strokeRect(.5, .5, w - 1, h - 1);
    c.beginPath(); c.moveTo(0, half + .5); c.lineTo(w, half + .5); c.stroke();
    c.font = '11px Monaco, monospace'; c.fillStyle = '#000';
    if (d.n < 2) { c.fillText('no data rows found', 20, 30); return; }
    var t0 = d.t[0], t1 = d.t[d.n - 1], X = function (t) { return 50 + (w - 60) * (t - t0) / Math.max(t1 - t0, 1e-6); };
    function trace(arr, y0, colr, label) {
      var m = Math.max.apply(null, arr.map(Math.abs).filter(isFinite)) || 1;
      c.strokeStyle = '#ccc'; c.beginPath(); c.moveTo(50, y0 + .5); c.lineTo(w - 10, y0 + .5); c.stroke();
      c.strokeStyle = colr; c.lineWidth = 1.5; c.beginPath();
      arr.forEach(function (v, i) { var y = y0 - v / m * (half / 2 - 14); if (i) c.lineTo(X(d.t[i]), y); else c.moveTo(X(d.t[i]), y); });
      c.stroke(); c.lineWidth = 1; c.fillStyle = '#000'; c.fillText(label + '  (±' + m.toFixed(m < 10 ? 1 : 0) + ')', 54, y0 - half / 2 + 16);
    }
    trace(d.sun, half / 2, '#d9403f', 'sun error, deg'); trace(d.rpm, half + half / 2, '#2a9bd6', 'wheel, rpm');
    c.fillStyle = '#000'; c.textAlign = 'right'; c.fillText((t1 - t0).toFixed(1) + ' s', w - 8, h - 6); c.textAlign = 'left';
    // settle: last time |sun| was over 3 deg, measured from the first sample over 3 deg
    var first = -1, lastOut = -1;
    d.sun.forEach(function (v, i) { if (Math.abs(v) > 3) { if (first < 0) first = i; lastOut = i; } });
    var peak = Math.max.apply(null, d.rpm.map(Math.abs));
    var tail = d.sun.slice(Math.floor(d.n * 0.8)).map(Math.abs), mean = tail.reduce(function (a, b) { return a + b; }, 0) / tail.length;
    stats.textContent = d.n + ' rows · peak wheel ' + peak.toFixed(0) + ' rpm · ' +
      (first >= 0 && lastOut < d.n - 1 ? 'inside 3° from ' + (d.t[lastOut + 1] - d.t[first]).toFixed(2) + ' s after the first big error' : 'never settled inside 3°') +
      ' · mean |error| over last 20 %: ' + mean.toFixed(2) + '°';
  }

  document.getElementById('log-plot').addEventListener('click', function () { plot(parse(ta.value)); });
  document.getElementById('log-png').addEventListener('click', function () { var a = document.createElement('a'); a.download = 'patpat_log_plot.png'; a.href = cv.toDataURL('image/png'); a.click(); });
  ta.addEventListener('dragover', function (e) { e.preventDefault(); });
  ta.addEventListener('drop', function (e) {
    e.preventDefault(); var f = e.dataTransfer.files[0]; if (!f) return;
    f.text().then(function (txt) { ta.value = txt; plot(parse(txt)); });
  });
  // draw an empty frame so the box isn't blank
  c.fillStyle = '#fff'; c.fillRect(0, 0, cv.width, cv.height); c.strokeRect(.5, .5, cv.width - 1, cv.height - 1);
  c.font = '11px Monaco, monospace'; c.fillStyle = '#555'; c.fillText('waiting for a log from the bench', 20, 30);
})();
