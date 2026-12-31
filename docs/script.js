/* WIIUpout — progressive enhancement for the GitHub Pages site.
   Slider, gallery filters, lightbox, dual-screen demo, mobile nav. No dependencies. */
(() => {
  'use strict';
  document.documentElement.classList.add('js');
  const reduced = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  /* ── Mobile navigation & header state ───────────────────────── */
  const toggle = document.querySelector('.nav-toggle');
  const nav = document.querySelector('.nav');
  if (toggle && nav) {
    toggle.addEventListener('click', () => {
      const open = toggle.getAttribute('aria-expanded') === 'true';
      toggle.setAttribute('aria-expanded', String(!open));
      nav.classList.toggle('is-open', !open);
    });
    nav.addEventListener('click', (e) => {
      if (e.target.closest('a')) {
        toggle.setAttribute('aria-expanded', 'false');
        nav.classList.remove('is-open');
      }
    });
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && nav.classList.contains('is-open')) {
        toggle.setAttribute('aria-expanded', 'false');
        nav.classList.remove('is-open');
        toggle.focus();
      }
    });
    document.addEventListener('click', (e) => {
      if (nav.classList.contains('is-open') && !e.target.closest('.hud-header')) {
        toggle.setAttribute('aria-expanded', 'false');
        nav.classList.remove('is-open');
      }
    });
  }

  const header = document.querySelector('.hud-header');
  const onScroll = () => header && header.classList.toggle('is-scrolled', window.scrollY > 24);
  window.addEventListener('scroll', onScroll, { passive: true });
  onScroll();

  /* Highlight the section currently in view */
  const navLinks = Array.from(document.querySelectorAll('.nav-link[href^="#"]'));
  const sections = navLinks.map((a) => document.querySelector(a.getAttribute('href'))).filter(Boolean);
  if ('IntersectionObserver' in window && sections.length) {
    const io = new IntersectionObserver((entries) => {
      entries.forEach((entry) => {
        if (!entry.isIntersecting) return;
        navLinks.forEach((a) => a.classList.toggle('is-active', a.getAttribute('href') === '#' + entry.target.id));
      });
    }, { rootMargin: '-25% 0px -65% 0px' });
    sections.forEach((s) => io.observe(s));
  }

  /* ── Showcase slider ────────────────────────────────────────── */
  const shell = document.querySelector('.slider-shell');
  if (shell) {
    const slides = Array.from(shell.querySelectorAll('.slide'));
    const thumbs = Array.from(shell.querySelectorAll('.slider-thumb'));
    const prev = shell.querySelector('.slider-btn.prev');
    const next = shell.querySelector('.slider-btn.next');
    const counter = shell.querySelector('.slider-counter b');
    const progress = shell.querySelector('.slider-progress i');
    let index = 0;
    let timer = null;
    const DELAY = 6000;

    shell.classList.add('js-ready');
    shell.setAttribute('role', 'region');
    shell.setAttribute('aria-roledescription', 'carousel');

    const render = () => {
      slides.forEach((s, i) => {
        s.classList.toggle('is-current', i === index);
        s.setAttribute('aria-hidden', String(i !== index));
      });
      thumbs.forEach((t, i) => {
        t.classList.toggle('is-current', i === index);
        t.setAttribute('aria-current', String(i === index));
      });
      if (counter) counter.textContent = String(index + 1).padStart(2, '0');
      if (progress) progress.style.width = ((index + 1) / slides.length * 100) + '%';
    };
    const go = (n) => { index = (n + slides.length) % slides.length; render(); };

    const stop = () => { if (timer) { clearInterval(timer); timer = null; } };
    const start = () => {
      stop();
      if (!reduced && slides.length > 1) timer = setInterval(() => go(index + 1), DELAY);
    };

    if (prev) prev.addEventListener('click', () => { go(index - 1); start(); });
    if (next) next.addEventListener('click', () => { go(index + 1); start(); });
    thumbs.forEach((t, i) => t.addEventListener('click', () => { go(i); start(); }));

    shell.addEventListener('mouseenter', stop);
    shell.addEventListener('mouseleave', start);
    shell.addEventListener('focusin', stop);
    shell.addEventListener('focusout', (e) => { if (!shell.contains(e.relatedTarget)) start(); });
    shell.addEventListener('keydown', (e) => {
      if (e.key === 'ArrowLeft') { e.preventDefault(); go(index - 1); start(); }
      if (e.key === 'ArrowRight') { e.preventDefault(); go(index + 1); start(); }
    });
    document.addEventListener('visibilitychange', () => document.hidden ? stop() : start());

    let touchX = null;
    shell.addEventListener('touchstart', (e) => { touchX = e.changedTouches[0].clientX; stop(); }, { passive: true });
    shell.addEventListener('touchend', (e) => {
      if (touchX === null) return;
      const dx = e.changedTouches[0].clientX - touchX;
      if (Math.abs(dx) > 45) go(index + (dx < 0 ? 1 : -1));
      touchX = null;
      start();
    }, { passive: true });

    render();
    start();
  }

  /* ── Dual-screen mode simulator ─────────────────────────────── */
  const demo = document.querySelector('.screen-demo');
  if (demo) {
    const tabs = Array.from(demo.querySelectorAll('.mode-tab'));
    const tv = demo.querySelector('.device-tv');
    const pad = demo.querySelector('.device-pad');
    const note = demo.querySelector('.demo-note');
    tabs.forEach((tab) => tab.addEventListener('click', () => {
      const mode = tab.dataset.mode;
      tabs.forEach((t) => t.setAttribute('aria-pressed', String(t === tab)));
      tv.classList.toggle('is-off', mode === 'gamepad-only');
      pad.classList.toggle('is-off', mode === 'tv-only');
      tv.classList.toggle('is-clean', mode === 'clean-tv' || mode === 'gamepad-only');
      pad.classList.toggle('is-clean', mode === 'clean-pad');
      if (note && tab.dataset.note) note.textContent = tab.dataset.note;
    }));
  }

  /* ── Gallery filters & lightbox ─────────────────────────────── */
  const gallery = document.querySelector('.gallery');
  if (gallery) {
    const shots = Array.from(gallery.querySelectorAll('.shot'));
    const filters = Array.from(document.querySelectorAll('.filter-btn'));
    const count = document.querySelector('.filter-count');
    gallery.classList.add('js-ready');
    if (filters.length) filters[0].classList.add('js-ready');
    document.querySelectorAll('.filter-bar').forEach((el) => el.classList.add('js-ready'));

    const visibleShots = () => shots.filter((s) => !s.classList.contains('is-hidden'));

    filters.forEach((btn) => btn.addEventListener('click', () => {
      const cat = btn.dataset.filter;
      filters.forEach((f) => f.setAttribute('aria-pressed', String(f === btn)));
      shots.forEach((s) => {
        const match = cat === 'all' || (s.dataset.cat || '').split(' ').includes(cat);
        s.classList.toggle('is-hidden', !match);
      });
      if (count) count.textContent = visibleShots().length + ' / ' + shots.length;
    }));
    if (count) count.textContent = shots.length + ' / ' + shots.length;

    const lightbox = document.querySelector('.lightbox');
    if (lightbox) {
      const img = lightbox.querySelector('img');
      const caption = lightbox.querySelector('.lb-caption');
      const counter = lightbox.querySelector('.lb-counter');
      const closeBtn = lightbox.querySelector('.lightbox-close');
      const prevBtn = lightbox.querySelector('.lightbox-arrow.prev');
      const nextBtn = lightbox.querySelector('.lightbox-arrow.next');
      let current = 0;
      let opener = null;
      let active = false;

      const show = (i) => {
        const list = visibleShots();
        if (!list.length) return;
        current = (i + list.length) % list.length;
        const shot = list[current];
        const link = shot.querySelector('a');
        const sourceImg = shot.querySelector('img');
        const fig = shot.querySelector('figcaption');
        img.src = sourceImg.src;
        img.alt = sourceImg.alt;
        caption.innerHTML = '';
        if (fig) {
          const tag = fig.querySelector('.tag');
          if (tag) {
            const badge = tag.cloneNode(true);
            badge.className = 'shot-tag' + (tag.classList.contains('pl') ? ' pl' : '');
            caption.appendChild(badge);
          }
          caption.appendChild(document.createTextNode(' ' + fig.textContent.replace(tag ? tag.textContent : '', '').trim()));
        }
        if (counter) counter.textContent = String(current + 1).padStart(2, '0') + ' / ' + String(list.length).padStart(2, '0');
      };

      const open = (shot, trigger) => {
        const list = visibleShots();
        const i = list.indexOf(shot);
        if (i < 0) return;
        opener = trigger;
        active = true;
        lightbox.hidden = false;
        document.body.classList.add('lightbox-open');
        show(i);
        closeBtn.focus();
      };
      const close = () => {
        active = false;
        lightbox.hidden = true;
        document.body.classList.remove('lightbox-open');
        if (opener) opener.focus();
      };

      shots.forEach((shot) => {
        const link = shot.querySelector('a');
        if (!link) return;
        link.addEventListener('click', (e) => {
          if (e.metaKey || e.ctrlKey || e.shiftKey || e.altKey) return;
          e.preventDefault();
          open(shot, link);
        });
      });
      if (closeBtn) closeBtn.addEventListener('click', close);
      if (prevBtn) prevBtn.addEventListener('click', () => show(current - 1));
      if (nextBtn) nextBtn.addEventListener('click', () => show(current + 1));
      lightbox.addEventListener('click', (e) => { if (e.target === lightbox) close(); });
      document.addEventListener('keydown', (e) => {
        if (!active) return;
        if (e.key === 'Escape') close();
        if (e.key === 'ArrowLeft') show(current - 1);
        if (e.key === 'ArrowRight') show(current + 1);
      });
    }
  }

  /* ── Expand / collapse all technical panels ─────────────────── */
  const expandAll = document.querySelector('.expand-all');
  if (expandAll) {
    const panels = Array.from(document.querySelectorAll('.changes-list .change'));
    let open = false;
    expandAll.addEventListener('click', () => {
      open = !open;
      panels.forEach((p) => { p.open = open; });
      expandAll.textContent = expandAll.dataset.toggle;
      expandAll.dataset.toggle = open ? expandAll.dataset.collapse : expandAll.dataset.expand;
    });
  }
})();
