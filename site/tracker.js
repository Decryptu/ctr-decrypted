(() => {
  const GAME = "Crash Team Racing";
  const STORAGE_KEY = "ctr_decrypted_map_v1";
  const DEFAULT_PORT = 38281;

  const els = {
    address: document.getElementById("ap-address"),
    slot: document.getElementById("ap-slot"),
    password: document.getElementById("ap-password"),
    connect: document.getElementById("ap-connect"),
    disconnect: document.getElementById("ap-disconnect"),
    status: document.getElementById("ap-status"),
    summary: document.getElementById("ap-summary"),
    search: document.getElementById("map-search"),
    state: document.getElementById("map-state"),
    regions: document.getElementById("map-regions"),
  };

  let idToName = new Map();
  let checkedIds = new Set();
  let missingIds = new Set();
  let connected = false;
  let socket = null;

  function loadPrefs() {
    try {
      const saved = JSON.parse(localStorage.getItem(STORAGE_KEY) || "{}");
      if (saved.address) els.address.value = saved.address;
      if (saved.slot) els.slot.value = saved.slot;
      if (saved.state) els.state.value = saved.state;
    } catch {}
  }

  function savePrefs() {
    try {
      localStorage.setItem(STORAGE_KEY, JSON.stringify({
        address: els.address.value.trim(),
        slot: els.slot.value.trim(),
        state: els.state.value,
      }));
    } catch {}
  }

  function parseRoomUrl(raw) {
    let text = raw.trim().replace(/^\/connect\s+/i, "").replace(/\/+$/, "");
    if (!text) throw new Error("Enter a room address such as archipelago.gg:38281.");
    if (/^archipelago:\/\//i.test(text)) {
      const u = new URL(text.replace(/^archipelago:\/\//i, "http://"));
      if (u.username && !els.slot.value.trim()) els.slot.value = decodeURIComponent(u.username);
      if (u.password && !els.password.value) els.password.value = decodeURIComponent(u.password);
      text = `${u.hostname}:${u.port || DEFAULT_PORT}`;
    }
    if (/^wss?:\/\//i.test(text)) return [text];
    const u = new URL(`ws://${text}`);
    const host = `${u.hostname}:${u.port || DEFAULT_PORT}`;
    const local = /^(localhost|127\.\d+\.\d+\.\d+|\[::1\])$/i.test(u.hostname);
    if (location.protocol === "https:" && !local) return [`wss://${host}/`];
    return [`wss://${host}/`, `ws://${host}/`];
  }

  function classifyGroup(name) {
    const dash = name.indexOf(" - ");
    if (dash > 0) return name.slice(0, dash);
    const colon = name.indexOf(": ");
    if (colon > 0) return name.slice(0, colon);
    return "Other";
  }

  function setStatus(text) {
    els.status.textContent = text;
  }

  function disconnect() {
    if (socket) {
      socket.onclose = socket.onerror = socket.onmessage = socket.onopen = null;
      socket.close();
      socket = null;
    }
    connected = false;
    els.connect.hidden = false;
    els.disconnect.hidden = true;
    setStatus("Disconnected.");
  }

  function connect() {
    disconnect();
    savePrefs();
    let urls;
    try {
      urls = parseRoomUrl(els.address.value);
    } catch (err) {
      setStatus(err.message);
      return;
    }
    const slot = els.slot.value.trim();
    if (!slot) {
      setStatus("Enter your slot name.");
      return;
    }
    const password = els.password.value;
    let idx = 0;

    function openNext() {
      const url = urls[idx];
      setStatus(`Connecting to ${url}…`);
      let opened = false;
      const ws = new WebSocket(url);
      socket = ws;
      ws.onopen = () => { opened = true; };
      ws.onmessage = ev => {
        let packets;
        try { packets = JSON.parse(ev.data); } catch { return; }
        if (!Array.isArray(packets)) return;
        for (const pkt of packets) {
          if (pkt.cmd === "RoomInfo") {
            ws.send(JSON.stringify([
              { cmd: "GetDataPackage", games: [GAME] },
              {
                cmd: "Connect",
                game: GAME,
                name: slot,
                password,
                uuid: (crypto.randomUUID ? crypto.randomUUID() : String(Math.random()).slice(2)),
                version: { major: 0, minor: 6, build: 0, class: "Version" },
                items_handling: 0,
                tags: ["Tracker"],
                slot_data: false,
              },
            ]));
          } else if (pkt.cmd === "DataPackage") {
            const gameData = pkt.data?.games?.[GAME];
            const locs = gameData?.location_name_to_id || {};
            idToName = new Map();
            for (const [name, id] of Object.entries(locs)) idToName.set(Number(id), name);
            render();
          } else if (pkt.cmd === "Connected") {
            connected = true;
            checkedIds = new Set(pkt.checked_locations || []);
            missingIds = new Set(pkt.missing_locations || []);
            els.connect.hidden = true;
            els.disconnect.hidden = false;
            setStatus(`Connected to ${slot} (read-only tracker).`);
            render();
          } else if (pkt.cmd === "RoomUpdate" && Array.isArray(pkt.checked_locations)) {
            for (const id of pkt.checked_locations) {
              checkedIds.add(id);
              missingIds.delete(id);
            }
            render();
          } else if (pkt.cmd === "ConnectionRefused") {
            setStatus(`Connection refused: ${(pkt.errors || []).join(", ") || "unknown error"}`);
            disconnect();
          }
        }
      };
      ws.onclose = () => {
        if (socket !== ws) return;
        socket = null;
        if (!opened && idx + 1 < urls.length) {
          idx += 1;
          openNext();
        } else if (connected) {
          connected = false;
          els.connect.hidden = false;
          els.disconnect.hidden = true;
          setStatus("Connection closed.");
        } else {
          setStatus("Could not reach the Archipelago server.");
        }
      };
    }

    openNext();
  }

  function render() {
    if (!connected) return;
    const allIds = [...checkedIds, ...missingIds];
    const query = els.search.value.trim().toLowerCase();
    const stateFilter = els.state.value;
    const groups = new Map();

    for (const id of allIds) {
      const isChecked = checkedIds.has(id);
      if (stateFilter === "checked" && !isChecked) continue;
      if (stateFilter === "unchecked" && isChecked) continue;
      const name = idToName.get(id) || `Location #${id}`;
      if (query && !name.toLowerCase().includes(query)) continue;
      const group = classifyGroup(name);
      if (!groups.has(group)) groups.set(group, []);
      groups.get(group).push({ name, isChecked });
    }

    els.summary.textContent = `Checked: ${checkedIds.size} / ${allIds.length} (${allIds.length ? Math.round((checkedIds.size / allIds.length) * 100) : 0}%)`;
    els.regions.innerHTML = "";
    if (groups.size === 0) {
      els.regions.textContent = "No checks match the current filters.";
      return;
    }

    for (const [group, list] of [...groups.entries()].sort((a, b) => a[0].localeCompare(b[0]))) {
      const done = list.filter(x => x.isChecked).length;
      const details = document.createElement("details");
      details.open = Boolean(query);
      details.style.cssText = "border:1px solid rgba(255,255,255,0.14);border-radius:6px;padding:0.5rem 0.75rem;";
      const summary = document.createElement("summary");
      summary.style.cssText = "cursor:pointer;font-weight:600;";
      summary.textContent = `${group} (${done}/${list.length})`;
      details.appendChild(summary);
      const ul = document.createElement("ul");
      ul.style.cssText = "list-style:none;padding:0.4rem 0 0;margin:0;display:grid;gap:0.2rem;";
      for (const item of list.sort((a, b) => a.name.localeCompare(b.name))) {
        const li = document.createElement("li");
        li.style.cssText = item.isChecked ? "opacity:0.55;text-decoration:line-through;" : "";
        li.textContent = `${item.isChecked ? "✓ " : "○ "}${item.name}`;
        ul.appendChild(li);
      }
      details.appendChild(ul);
      els.regions.appendChild(details);
    }
  }

  loadPrefs();
  els.connect.addEventListener("click", connect);
  els.disconnect.addEventListener("click", disconnect);
  for (const el of [els.search, els.state]) {
    el.addEventListener("input", () => { savePrefs(); render(); });
    el.addEventListener("change", () => { savePrefs(); render(); });
  }
})();
