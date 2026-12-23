// Every page: the side menu (a drawer under 1060px) and the latest release's
// version and download links.
(function () {
  "use strict";
  const REPO = "Decryptu/ctr-decrypted";

  // Copy only command examples, never folder layouts or the live YAML preview.
  for (const code of document.querySelectorAll("pre > code.language-sh, pre > code.language-powershell")) {
    const pre = code.parentElement;
    const wrap = document.createElement("div");
    wrap.className = "command-block";
    const button = document.createElement("button");
    button.type = "button";
    button.className = "btn-small command-copy";
    button.textContent = "Copy command";
    const status = document.createElement("span");
    status.className = "status";
    status.setAttribute("role", "status");
    pre.before(wrap);
    wrap.append(button, status, pre);
    button.addEventListener("click", async () => {
      try {
        await navigator.clipboard.writeText(code.textContent.replace(/\n$/, ""));
        status.textContent = "Copied.";
      } catch (e) {
        const selection = window.getSelection();
        const range = document.createRange();
        range.selectNodeContents(code);
        selection.removeAllRanges();
        selection.addRange(range);
        status.textContent = "Press Ctrl+C (Command+C on Mac) to copy the selected command.";
      }
    });
  }

  // Drawer -----------------------------------------------------------------
  const side = document.getElementById("side");
  const scrim = document.querySelector(".scrim");
  const openBtn = document.querySelector(".menu-btn");
  const closeBtn = document.querySelector(".close-btn");
  const wide = window.matchMedia("(min-width: 1060px)");
  function setOpen(open) {
    if (wide.matches) open = false;
    side.classList.toggle("open", open);
    scrim.hidden = !open;
    openBtn.setAttribute("aria-expanded", String(open));
    document.body.style.overflow = open ? "hidden" : "";
    if (open) (side.querySelector("[aria-current]") || side.querySelector("a")).focus({ preventScroll: true });
    else if (document.activeElement && side.contains(document.activeElement)) openBtn.focus();
  }
  openBtn.addEventListener("click", () => setOpen(true));
  closeBtn.addEventListener("click", () => setOpen(false));
  scrim.addEventListener("click", () => setOpen(false));
  document.addEventListener("keydown", (e) => { if (e.key === "Escape" && side.classList.contains("open")) setOpen(false); });
  side.addEventListener("click", (e) => { if (e.target.closest("a") && !wide.matches) setOpen(false); });
  wide.addEventListener("change", () => setOpen(false));
  // Submenus open and close with their arrow button.
  for (const btn of side.querySelectorAll(".nav-toggle")) {
    btn.addEventListener("click", () => {
      const group = btn.closest(".nav-group");
      const open = !group.classList.contains("open");
      group.classList.toggle("open", open);
      document.getElementById(btn.getAttribute("aria-controls")).hidden = !open;
      btn.setAttribute("aria-expanded", String(open));
    });
  }
  // Keep the current page in view in a long menu.
  const cur = side.querySelector("nav a[aria-current]");
  if (cur && cur.offsetTop > side.clientHeight * 0.6) side.scrollTop = cur.offsetTop - side.clientHeight / 3;

  // Game menus: up and down move the selection, and the home page's main menu
  // shows the highlighted row's pane beside it.
  for (const menu of document.querySelectorAll("[data-menu]")) {
    const items = () => [...menu.querySelectorAll("a")].filter((a) => a.offsetParent);
    menu.addEventListener("keydown", (e) => {
      const move = { ArrowDown: 1, ArrowUp: -1 }[e.key];
      const list = items();
      const at = list.indexOf(document.activeElement);
      // Past either end the key scrolls the page again.
      if (!move || at < 0 || !list[at + move]) return;
      e.preventDefault();
      list[at + move].focus();
    });
    if (menu.dataset.menu !== "preview") continue;
    const panes = document.querySelectorAll("#preview > [data-for]");
    const select = (e) => {
      const row = e.target.closest("a");
      if (!row) return;
      for (const a of items()) a.classList.toggle("sel", a === row);
      for (const p of panes) p.hidden = p.dataset.for !== row.dataset.pane;
    };
    menu.addEventListener("mouseover", select);
    menu.addEventListener("focusin", select);
    // The first arrow key on the title screen picks the menu up, as on a pad.
    document.addEventListener("keydown", (e) => {
      if (e.key !== "ArrowDown" || document.activeElement !== document.body || scrollY > 0) return;
      e.preventDefault();
      menu.querySelector(".sel").focus();
    });
  }

  // Latest release -----------------------------------------------------------
  // One API call per session; without it the links stay on the releases page.
  async function latest() {
    const KEY = "ctr-latest-release";
    try {
      const hit = JSON.parse(sessionStorage.getItem(KEY) || "null");
      if (hit && Date.now() - hit.at < 3600e3) return hit.rel;
    } catch (e) { /* no storage */ }
    const r = await fetch(`https://api.github.com/repos/${REPO}/releases/latest`, { headers: { Accept: "application/vnd.github+json" } });
    if (!r.ok) throw new Error(r.status);
    const j = await r.json();
    const rel = { tag: j.tag_name, url: j.html_url, assets: j.assets.map((a) => ({ name: a.name, url: a.browser_download_url, size: a.size })) };
    try { sessionStorage.setItem(KEY, JSON.stringify({ at: Date.now(), rel })); } catch (e) { /* no storage */ }
    return rel;
  }
  const PICK = {
    windows: (n) => /-windows-x86\.zip$/.test(n) && !/box-authoring/.test(n),
    linux: (n) => /-linux-x86_64\.tar\.gz$/.test(n) && !/box-authoring/.test(n),
    "linux-arm64": (n) => /-linux-arm64\.tar\.gz$/.test(n) && !/box-authoring/.test(n),
    macos: (n) => /-macos-arm64\.tar\.gz$/.test(n) && !/box-authoring/.test(n),
    apworld: (n) => n === "ctr.apworld",
  };
  window.ctrRelease = latest().then((rel) => {
    for (const e of document.querySelectorAll("[data-latest-version]")) e.textContent = rel.tag;
    for (const a of document.querySelectorAll("[data-download]")) {
      const kind = a.dataset.download;
      const asset = PICK[kind] && rel.assets.find((x) => PICK[kind](x.name));
      if (asset) {
        a.href = asset.url;
        const size = a.querySelector("[data-size]");
        if (size) size.textContent = `${(asset.size / 1048576).toFixed(1)} MB`;
      } else if (kind === "page") a.href = rel.url;
    }
    return rel;
  }).catch(() => null);

})();
