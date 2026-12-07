/* Tabs, lightbox, gallery filters, clock. No dependencies. */
(function () {
  document.documentElement.classList.add('js');
  // Clock in the menu bar
  var clock = document.querySelector('.menubar .clock');
  function tick(){ if(!clock) return; var d=new Date(); clock.textContent=d.toLocaleTimeString([], {hour:'numeric',minute:'2-digit'}); }
  tick(); setInterval(tick, 20000);

  // Tabs: every .tabs strip controls the .panel sections that follow it inside the same parent
  document.querySelectorAll('.tabs').forEach(function (strip) {
    var parent = strip.parentNode;
    var panels = Array.prototype.filter.call(parent.children, function (el) { return el.classList.contains('panel'); });
    var buttons = Array.prototype.slice.call(strip.querySelectorAll('button[data-tab]'));
    if (!buttons.length || !panels.length) return;
    var all = document.createElement('button'); all.type='button'; all.className='showall'; all.textContent='Show all';
    strip.appendChild(all);
    function show(id, push) {
      parent.classList.remove('showing-all');
      panels.forEach(function (p) { p.hidden = (p.id !== id); });
      buttons.forEach(function (b) { b.setAttribute('aria-selected', b.dataset.tab === id ? 'true' : 'false'); });
      if (push && history.replaceState) history.replaceState(null, '', '#' + id);
    }
    function showAll() { parent.classList.add('showing-all'); panels.forEach(function (p) { p.hidden = false; }); buttons.forEach(function (b) { b.setAttribute('aria-selected','false'); }); }
    buttons.forEach(function (b) { b.addEventListener('click', function () { show(b.dataset.tab, true); window.scrollTo({top: strip.getBoundingClientRect().top + window.scrollY - 40, behavior: 'smooth'}); }); });
    all.addEventListener('click', showAll);
    var hash = location.hash.replace('#', '');
    var target = hash && panels.some(function (p) { return p.id === hash; }) ? hash : null;
    if (!target && hash) { var inner = document.getElementById(hash); var owner = inner && inner.closest && inner.closest('.panel'); if (owner && panels.indexOf(owner) > -1) target = owner.id; }
    show(target || panels[0].id, false);
    if (target && hash !== target) { setTimeout(function(){ var el=document.getElementById(hash); el && el.scrollIntoView(); }, 0); }
    window.addEventListener('hashchange', function () { var h = location.hash.replace('#',''); if (panels.some(function(p){return p.id===h;})) show(h,false); });
  });

  // Lightbox for a.zoom links
  var zooms = Array.prototype.slice.call(document.querySelectorAll('a.zoom'));
  if (zooms.length && window.HTMLDialogElement) {
    var dlg = document.createElement('dialog'); dlg.className = 'lightbox window';
    dlg.innerHTML = '<div class="titlebar"><span class="box close" data-close></span><p class="title">Picture</p><span class="box zoom"></span></div><img alt=""><div class="lb-cap"><button type="button" data-prev>&larr; Prev</button><span></span><button type="button" data-next>Next &rarr;</button></div>';
    document.body.appendChild(dlg);
    var img = dlg.querySelector('img'), cap = dlg.querySelector('.lb-cap span'), ttl = dlg.querySelector('.title'), cur = 0;
    function visible(){ return zooms.filter(function(a){ return a.offsetParent !== null; }); }
    function open(i) {
      var list = visible(); if (!list.length) return; cur = (i + list.length) % list.length; var a = list[cur];
      img.src = a.getAttribute('href'); var fc = a.parentNode.querySelector('figcaption') || a.querySelector('img');
      var text = a.dataset.caption || (fc && (fc.textContent || fc.alt)) || ''; cap.textContent = text; img.alt = text; ttl.textContent = a.dataset.title || (cur+1) + ' of ' + list.length;
      if (!dlg.open) dlg.showModal();
    }
    zooms.forEach(function (a) { a.addEventListener('click', function (e) { e.preventDefault(); open(visible().indexOf(a)); }); });
    dlg.querySelector('[data-prev]').addEventListener('click', function(){ open(cur-1); });
    dlg.querySelector('[data-next]').addEventListener('click', function(){ open(cur+1); });
    dlg.querySelector('[data-close]').addEventListener('click', function(){ dlg.close(); });
    dlg.addEventListener('click', function (e) { if (e.target === dlg) dlg.close(); });
    dlg.addEventListener('keydown', function (e) { if (e.key === 'ArrowLeft') open(cur-1); if (e.key === 'ArrowRight') open(cur+1); });
  }

  // Gallery filters
  var chips = document.querySelectorAll('.chips button[data-filter]');
  if (chips.length) {
    var items = document.querySelectorAll('.gallery-grid li');
    function apply(f) {
      chips.forEach(function (c) { c.setAttribute('aria-pressed', c.dataset.filter === f ? 'true' : 'false'); });
      items.forEach(function (li) { li.hidden = !(f === 'all' || (li.dataset.tags || '').split(' ').indexOf(f) > -1); });
      if (history.replaceState) history.replaceState(null, '', f === 'all' ? location.pathname : '#' + f);
    }
    chips.forEach(function (c) { c.addEventListener('click', function () { apply(c.dataset.filter); }); });
    var h = location.hash.replace('#', ''); apply(h && Array.prototype.some.call(chips, function(c){return c.dataset.filter===h;}) ? h : 'all');
  }
})();

/* Scrub a project thumbnail: moving the mouse up and down the picture steps through its photos */
(function () {
  document.querySelectorAll('[data-flip]').forEach(function (el) {
    var list = (el.getAttribute('data-flip') || '').split('|').filter(Boolean);
    if (list.length < 2) return;
    var isImg = el.tagName === 'IMG', cur = 0, loaded = false;
    function set(n) { if (n === cur) return; cur = n; if (isImg) el.src = list[n]; else el.style.backgroundImage = 'url(' + list[n] + ')'; }
    function preload() { if (loaded) return; loaded = true; list.forEach(function (s) { var im = new Image(); im.src = s; }); }
    el.addEventListener('mouseenter', preload);
    el.addEventListener('mousemove', function (e) {
      var r = el.getBoundingClientRect();
      var n = Math.min(list.length - 1, Math.max(0, Math.floor((e.clientY - r.top) / r.height * list.length)));
      set(n);
    });
    el.addEventListener('mouseleave', function () { set(0); });
  });
})();
