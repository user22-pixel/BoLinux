/* BoLinux — interações do site (JavaScript puro) */
(function () {
  'use strict';

  var doc = document.documentElement;
  doc.classList.add('js');
  var semMovimento = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  /* ---------- Topo e menu ---------- */
  var topo = document.getElementById('topo');
  var menu = document.getElementById('menu');
  var menuBotao = document.getElementById('menu-botao');

  function aoRolar() {
    topo.classList.toggle('rolou', window.scrollY > 8);
  }
  window.addEventListener('scroll', aoRolar, { passive: true });
  aoRolar();

  function fecharMenu() {
    menu.classList.remove('aberto');
    topo.classList.remove('menu-aberto');
    menuBotao.setAttribute('aria-expanded', 'false');
    menuBotao.setAttribute('aria-label', 'Abrir menu');
  }
  menuBotao.addEventListener('click', function () {
    var abrir = !menu.classList.contains('aberto');
    if (!abrir) { fecharMenu(); return; }
    menu.classList.add('aberto');
    topo.classList.add('menu-aberto');
    menuBotao.setAttribute('aria-expanded', 'true');
    menuBotao.setAttribute('aria-label', 'Fechar menu');
  });
  menu.addEventListener('click', function (e) {
    if (e.target.closest('a')) fecharMenu();
  });
  document.addEventListener('keydown', function (e) {
    if (e.key === 'Escape') fecharMenu();
  });

  /* ---------- Link ativo do menu ---------- */
  var links = Array.prototype.slice.call(menu.querySelectorAll('a[href^="#"]'));
  if ('IntersectionObserver' in window) {
    var observaSecao = new IntersectionObserver(function (entradas) {
      entradas.forEach(function (entrada) {
        if (!entrada.isIntersecting) return;
        links.forEach(function (link) {
          link.classList.toggle('ativo', link.getAttribute('href') === '#' + entrada.target.id);
        });
      });
    }, { rootMargin: '-45% 0px -50% 0px' });
    links.forEach(function (link) {
      var alvo = document.querySelector(link.getAttribute('href'));
      if (alvo) observaSecao.observe(alvo);
    });
    var inicio = document.getElementById('inicio');
    new IntersectionObserver(function (entradas) {
      if (entradas[0].isIntersecting) links.forEach(function (l) { l.classList.remove('ativo'); });
    }, { rootMargin: '-45% 0px -50% 0px' }).observe(inicio);
  }

  /* ---------- Animação de entrada ---------- */
  var revelar = Array.prototype.slice.call(document.querySelectorAll('.revelar'));
  if ('IntersectionObserver' in window && !semMovimento) {
    var observaRevelar = new IntersectionObserver(function (entradas) {
      entradas.forEach(function (entrada) {
        if (!entrada.isIntersecting) return;
        entrada.target.classList.add('visivel');
        observaRevelar.unobserve(entrada.target);
      });
    }, { threshold: 0.12, rootMargin: '0px 0px -40px 0px' });
    revelar.forEach(function (el) {
      var irmaos = Array.prototype.filter.call(el.parentNode.children, function (f) {
        return f.classList.contains('revelar');
      });
      el.style.setProperty('--atraso', Math.min(irmaos.indexOf(el), 6) * 0.07 + 's');
      observaRevelar.observe(el);
    });
  } else {
    revelar.forEach(function (el) { el.classList.add('visivel'); });
  }

  /* ---------- Bola do início acompanha o ponteiro ---------- */
  var bola = document.querySelector('.inicio__bola');
  if (bola && !semMovimento && window.matchMedia('(pointer: fine)').matches) {
    window.addEventListener('pointermove', function (e) {
      var x = (e.clientX / window.innerWidth - 0.5) * 60;
      var y = (e.clientY / window.innerHeight - 0.5) * 60;
      bola.style.transform = 'translate(' + x + 'px,' + y + 'px)';
    }, { passive: true });
  }

  /* ---------- Botões de copiar ---------- */
  function copiarTexto(texto) {
    if (navigator.clipboard && window.isSecureContext) {
      return navigator.clipboard.writeText(texto);
    }
    return new Promise(function (ok, erro) {
      var area = document.createElement('textarea');
      area.value = texto;
      area.setAttribute('readonly', '');
      area.style.position = 'fixed';
      area.style.opacity = '0';
      document.body.appendChild(area);
      area.select();
      var copiou = false;
      try { copiou = document.execCommand('copy'); } catch (e) { copiou = false; }
      document.body.removeChild(area);
      if (copiou) ok(); else erro();
    });
  }
  Array.prototype.forEach.call(document.querySelectorAll('.copiar'), function (botao) {
    botao.addEventListener('click', function () {
      copiarTexto(botao.getAttribute('data-copiar')).then(function () {
        botao.textContent = 'Copiado';
        botao.classList.add('feito');
      }, function () {
        botao.textContent = 'Não copiou';
      }).then(function () {
        setTimeout(function () {
          botao.textContent = 'Copiar';
          botao.classList.remove('feito');
        }, 1800);
      });
    });
  });

  /* ---------- Abas da documentação ---------- */
  var abas = Array.prototype.slice.call(document.querySelectorAll('[role="tab"]'));
  function abrirAba(aba, focar) {
    abas.forEach(function (outra) {
      var ativa = outra === aba;
      outra.setAttribute('aria-selected', ativa ? 'true' : 'false');
      outra.tabIndex = ativa ? 0 : -1;
      document.getElementById(outra.getAttribute('aria-controls')).hidden = !ativa;
    });
    if (focar) aba.focus();
  }
  abas.forEach(function (aba, i) {
    aba.addEventListener('click', function () { abrirAba(aba, false); });
    aba.addEventListener('keydown', function (e) {
      var destino = null;
      if (e.key === 'ArrowRight') destino = abas[(i + 1) % abas.length];
      if (e.key === 'ArrowLeft') destino = abas[(i - 1 + abas.length) % abas.length];
      if (e.key === 'Home') destino = abas[0];
      if (e.key === 'End') destino = abas[abas.length - 1];
      if (destino) { e.preventDefault(); abrirAba(destino, true); }
    });
  });

})();
