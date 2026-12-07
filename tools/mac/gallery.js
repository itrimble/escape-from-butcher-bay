(() => {
  const reduced = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  const staticMode = new URLSearchParams(location.search).has('static');
  if (staticMode) document.documentElement.classList.add('static');

  // The range input covers the whole figure, so the whole image is the slider,
  // not just the visible handle.
  const setPos = (box, value) => {
    const v = Math.max(0, Math.min(100, value));
    box.style.setProperty('--pos', v + '%');
    const range = box.querySelector('input');
    if (range && Number(range.value) !== v) range.value = v;
  };

  document.querySelectorAll('.compare').forEach((box) => {
    const range = box.querySelector('input');
    let touched = false;
    let demo = 0;
    const stop = () => { touched = true; cancelAnimationFrame(demo); };
    if (range) {
      range.addEventListener('input', () => {
        stop();
        setPos(box, Number(range.value));
      });
    }
    box.addEventListener('pointerdown', stop);
    box.addEventListener('keydown', stop);
    setPos(box, 50);
    if (!reduced && !staticMode) {
      const start = performance.now();
      const tick = (now) => {
        if (touched) return;
        const t = Math.min(1, (now - start) / 3200);
        setPos(box, 50 + 16 * Math.sin(t * Math.PI));
        if (t < 1) demo = requestAnimationFrame(tick);
      };
      demo = requestAnimationFrame(tick);
    }
  });

  const countUp = (el) => {
    if (el.dataset.done) return;
    el.dataset.done = '1';
    const target = parseFloat(el.dataset.count || '0');
    const decimals = Number(el.dataset.decimals || 0);
    const suffix = el.dataset.suffix || '';
    if (reduced) {
      el.textContent = target.toFixed(decimals) + suffix;
      return;
    }
    const start = performance.now();
    const tick = (now) => {
      const t = Math.min(1, (now - start) / 1200);
      const eased = 1 - Math.pow(1 - t, 3);
      el.textContent = (target * eased).toFixed(decimals) + suffix;
      if (t < 1) requestAnimationFrame(tick);
    };
    requestAnimationFrame(tick);
  };

  const reveal = (el) => {
    el.classList.add('in');
    el.querySelectorAll('[data-count]').forEach(countUp);
  };

  if (reduced || staticMode || !('IntersectionObserver' in window)) {
    document.querySelectorAll('.reveal').forEach(reveal);
  } else {
    const io = new IntersectionObserver((entries) => {
      entries.forEach((entry) => {
        if (!entry.isIntersecting) return;
        reveal(entry.target);
        io.unobserve(entry.target);
      });
    }, { threshold: 0.12 });
    document.querySelectorAll('.reveal').forEach((el) => io.observe(el));
  }

  // Thin reading-progress bar.
  let queued = 0;
  const progress = () => {
    queued = 0;
    const root = document.documentElement;
    const max = root.scrollHeight - root.clientHeight;
    root.style.setProperty('--p',
      (max > 0 ? (root.scrollTop / max) * 100 : 0).toFixed(2) + '%');
  };
  window.addEventListener('scroll', () => {
    if (!queued) queued = requestAnimationFrame(progress);
  }, { passive: true });
  progress();
})();
