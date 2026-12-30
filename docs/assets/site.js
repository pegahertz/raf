// Full-screen view for every <a class="shot" href="picture"> on the page. Without this script the link opens the picture itself.
(() => {
  const shots = [...document.querySelectorAll("a.shot")];
  if (!shots.length || !window.HTMLDialogElement) return;

  const icon = name => `<svg class="icon" viewBox="0 0 12 12" aria-hidden="true"><path d="${{
    prev: "M6 1h2v1h-2zM5 2h3v1h-3zM4 3h3v1h-3zM3 4h3v1h-3zM2 5h3v1h-3zM2 6h3v1h-3zM3 7h3v1h-3zM4 8h3v1h-3zM5 9h3v1h-3zM6 10h2v1h-2z",
    next: "M4 1h2v1h-2zM4 2h3v1h-3zM5 3h3v1h-3zM6 4h3v1h-3zM7 5h3v1h-3zM7 6h3v1h-3zM6 7h3v1h-3zM5 8h3v1h-3zM4 9h3v1h-3zM4 10h2v1h-2z",
    close: "M1 1h2v1h-2zM9 1h2v1h-2zM1 2h3v1h-3zM8 2h3v1h-3zM2 3h3v1h-3zM7 3h3v1h-3zM3 4h6v1h-6zM4 5h4v1h-4zM4 6h4v1h-4zM3 7h6v1h-6zM2 8h3v1h-3zM7 8h3v1h-3zM1 9h3v1h-3zM8 9h3v1h-3zM1 10h2v1h-2zM9 10h2v1h-2z"
  }[name]}"/></svg>`;

  const box = document.createElement("dialog");
  box.className = "lightbox";
  box.setAttribute("aria-label", "Screenshot");
  box.innerHTML = `<div class="bar"><span class="led"></span><span class="title"></span>
    <button type="button" data-go="-1" aria-label="Previous picture">${icon("prev")}</button>
    <button type="button" data-go="1" aria-label="Next picture">${icon("next")}</button>
    <button type="button" data-close aria-label="Close">${icon("close")}</button></div>
    <div class="stage"><img alt=""></div><p class="about"></p>`;
  document.body.append(box);

  const stage = box.querySelector(".stage"), picture = stage.querySelector("img");
  let now = 0;
  const show = i => {
    now = (i + shots.length) % shots.length;
    const from = shots[now].querySelector("img");
    stage.classList.remove("full");
    picture.src = shots[now].href;
    picture.alt = from.alt;
    box.querySelector(".title").textContent = `${shots[now].dataset.title}  ${now + 1}/${shots.length}`;
    box.querySelector(".about").textContent = from.alt;
  };

  shots.forEach((a, i) => a.addEventListener("click", e => {
    if (e.ctrlKey || e.metaKey || e.shiftKey) return;
    e.preventDefault();
    show(i);
    box.showModal();
  }));
  box.addEventListener("click", e => {
    const step = e.target.closest("[data-go]");
    if (step) show(now + Number(step.dataset.go));
    else if (e.target === picture) stage.classList.toggle("full");
    else if (e.target === stage || e.target.closest("[data-close]")) box.close();
  });
  box.addEventListener("keydown", e => {
    if (e.key === "ArrowLeft") show(now - 1);
    if (e.key === "ArrowRight") show(now + 1);
  });
})();
