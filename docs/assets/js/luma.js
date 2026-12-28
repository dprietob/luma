// SPDX-License-Identifier: GPL-3.0-or-later
// Luma · sitio de documentación: menú, pestañas de instalación, copiar, índice activo,
// visor de imágenes y botón de volver arriba. La página funciona también sin este script.
(function () {
  'use strict';
  var $ = function (sel, root) { return (root || document).querySelector(sel); };
  var $$ = function (sel, root) { return Array.prototype.slice.call((root || document).querySelectorAll(sel)); };

  // Barra superior con borde al desplazarse y botón de volver arriba.
  var topbar = $('.topbar');
  var totop = $('.totop');
  function onScroll() {
    var y = window.scrollY;
    if (topbar) topbar.classList.toggle('scrolled', y > 8);
    if (totop) totop.classList.toggle('show', y > 900);
  }
  window.addEventListener('scroll', onScroll, { passive: true });
  onScroll();

  // Menú en pantallas estrechas.
  var nav = $('#mainnav');
  var toggle = $('.navtoggle');
  if (nav && toggle) {
    toggle.addEventListener('click', function () {
      var open = nav.classList.toggle('open');
      toggle.setAttribute('aria-expanded', open ? 'true' : 'false');
    });
    $$('a', nav).forEach(function (a) {
      a.addEventListener('click', function () {
        nav.classList.remove('open');
        toggle.setAttribute('aria-expanded', 'false');
      });
    });
  }

  // Selector de idioma: se cierra al pulsar fuera o con Escape; conserva la sección actual.
  var langmenu = $('.langmenu');
  if (langmenu) {
    document.addEventListener('click', function (e) {
      if (langmenu.open && !langmenu.contains(e.target)) langmenu.open = false;
    });
    document.addEventListener('keydown', function (e) {
      if (e.key === 'Escape' && langmenu.open) { langmenu.open = false; $('summary', langmenu).focus(); }
    });
    $$('.langmenu-list a, .footer-langs a').forEach(function (a) {
      a.addEventListener('click', function () {
        if (location.hash) a.href = a.getAttribute('href').split('#')[0] + location.hash;
      });
    });
  }

  // Pestañas de instalación (teclado: flechas, Inicio y Fin).
  var tabs = $$('.tab');
  function select(tab, focus) {
    tabs.forEach(function (t) {
      var on = t === tab;
      t.setAttribute('aria-selected', on ? 'true' : 'false');
      t.tabIndex = on ? 0 : -1;
      var panel = document.getElementById(t.getAttribute('aria-controls'));
      if (panel) panel.hidden = !on;
    });
    if (focus) tab.focus();
  }
  tabs.forEach(function (tab, i) {
    tab.addEventListener('click', function () { select(tab, false); });
    tab.addEventListener('keydown', function (e) {
      var n = null;
      if (e.key === 'ArrowRight') n = (i + 1) % tabs.length;
      else if (e.key === 'ArrowLeft') n = (i - 1 + tabs.length) % tabs.length;
      else if (e.key === 'Home') n = 0;
      else if (e.key === 'End') n = tabs.length - 1;
      if (n !== null) { e.preventDefault(); select(tabs[n], true); }
    });
  });

  // Copiar órdenes.
  $$('.copy').forEach(function (btn) {
    var label = $('span', btn);
    var original = label ? label.textContent : '';
    btn.addEventListener('click', function () {
      var code = $('code', btn.parentNode).textContent;
      var done = function () {
        btn.classList.add('done');
        if (label) label.textContent = btn.getAttribute('data-copied');
        setTimeout(function () { btn.classList.remove('done'); if (label) label.textContent = original; }, 1600);
      };
      if (navigator.clipboard && window.isSecureContext) {
        navigator.clipboard.writeText(code).then(done, function () {});
      } else {
        var ta = document.createElement('textarea');
        ta.value = code; ta.setAttribute('readonly', ''); ta.style.position = 'fixed'; ta.style.opacity = '0';
        document.body.appendChild(ta); ta.select();
        try { document.execCommand('copy'); done(); } catch (err) { /* sin portapapeles */ }
        document.body.removeChild(ta);
      }
    });
  });

  // Sección activa en el índice del manual y en la barra superior.
  var tocLinks = $$('.toc a[href^="#"]');
  var navLinks = $$('.mainnav a[href^="#"]');
  var docs = $$('.doc');
  var bands = $$('main > section[id]');
  function activate(links, id) {
    links.forEach(function (a) { a.classList.toggle('active', a.getAttribute('href') === '#' + id); });
  }
  function current(list, offset) {
    var id = null;
    for (var i = 0; i < list.length; i++) {
      if (list[i].getBoundingClientRect().top <= offset) id = list[i].id; else break;
    }
    return id;
  }
  var ticking = false;
  function spy() {
    ticking = false;
    var off = (topbar ? topbar.offsetHeight : 64) + 40;
    var band = current(bands, off);
    activate(navLinks, band);
    var doc = band === 'manual' ? current(docs, off) : null;
    activate(tocLinks, doc);
    if (doc) {
      var link = $('.toc a.active');
      var box = $('.toc');
      if (link && box && box.scrollHeight > box.clientHeight) {
        var top = link.offsetTop - box.offsetTop;
        if (top < box.scrollTop + 40 || top > box.scrollTop + box.clientHeight - 60) {
          box.scrollTop = top - box.clientHeight / 2;
        }
      }
    }
  }
  window.addEventListener('scroll', function () {
    if (!ticking) { ticking = true; window.requestAnimationFrame(spy); }
  }, { passive: true });
  spy();

  // En pantallas estrechas, el índice se cierra al elegir una sección.
  var tocBox = $('.toc-box');
  var narrow = window.matchMedia('(max-width: 900px)');
  function syncToc() { if (tocBox) tocBox.open = !narrow.matches; }
  syncToc();
  if (narrow.addEventListener) narrow.addEventListener('change', syncToc);
  tocLinks.forEach(function (a) {
    a.addEventListener('click', function () { if (narrow.matches && tocBox) tocBox.open = false; });
  });
  if (tocBox) {
    $('summary', tocBox).addEventListener('click', function (e) { if (!narrow.matches) e.preventDefault(); });
  }

  // Visor de capturas.
  var box = $('.lightbox');
  if (box) {
    var big = $('img', box);
    var last = null;
    var close = function () { box.hidden = true; document.body.style.overflow = ''; if (last) last.focus(); };
    $$('.shot-zoom').forEach(function (btn) {
      btn.addEventListener('click', function () {
        var img = $('img', btn);
        big.src = img.currentSrc || img.src;
        big.alt = img.alt;
        last = btn;
        box.hidden = false;
        document.body.style.overflow = 'hidden';
        $('.lightbox-close', box).focus();
      });
    });
    box.addEventListener('click', close);
    document.addEventListener('keydown', function (e) { if (e.key === 'Escape' && !box.hidden) close(); });
  }
})();
