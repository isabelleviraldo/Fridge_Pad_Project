"use strict";

const POLL_INTERVAL_MS = 3000;
const REQUEST_TIMEOUT_MS = 8000;
const MAX_TEXT_LENGTH = 27; // Keep in sync with temp_api_call/app.py.

// -----------------------------------------------------------------------------
// 5x7 font copied from e-ink-display-arduino-ws.ino. Each glyph is five column
// bytes, with the lowest bit at the top.
// -----------------------------------------------------------------------------
const FONT_CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+";
const FONT = [
  // A-Z
  0x7E,0x09,0x09,0x09,0x7E,  0x7F,0x49,0x49,0x49,0x36,
  0x3E,0x41,0x41,0x41,0x22,  0x7F,0x41,0x41,0x22,0x1C,
  0x7F,0x49,0x49,0x49,0x41,  0x7F,0x09,0x09,0x09,0x01,
  0x3E,0x41,0x49,0x49,0x7A,  0x7F,0x08,0x08,0x08,0x7F,
  0x00,0x41,0x7F,0x41,0x00,  0x20,0x40,0x41,0x3F,0x01,
  0x7F,0x08,0x14,0x22,0x41,  0x7F,0x40,0x40,0x40,0x40,
  0x7F,0x02,0x0C,0x02,0x7F,  0x7F,0x04,0x08,0x10,0x7F,
  0x3E,0x41,0x41,0x41,0x3E,  0x7F,0x09,0x09,0x09,0x06,
  0x3E,0x41,0x51,0x21,0x5E,  0x7F,0x09,0x19,0x29,0x46,
  0x46,0x49,0x49,0x49,0x31,  0x01,0x01,0x7F,0x01,0x01,
  0x3F,0x40,0x40,0x40,0x3F,  0x1F,0x20,0x40,0x20,0x1F,
  0x7F,0x20,0x18,0x20,0x7F,  0x63,0x14,0x08,0x14,0x63,
  0x07,0x08,0x70,0x08,0x07,  0x61,0x51,0x49,0x45,0x43,
  // 0-9
  0x3E,0x45,0x49,0x51,0x3E,  0x00,0x41,0x7F,0x40,0x00,
  0x42,0x61,0x51,0x49,0x46,  0x21,0x41,0x45,0x4B,0x31,
  0x18,0x14,0x12,0x7F,0x10,  0x27,0x45,0x45,0x45,0x39,
  0x3C,0x4A,0x49,0x49,0x30,  0x01,0x71,0x09,0x05,0x03,
  0x36,0x49,0x49,0x49,0x36,  0x06,0x49,0x49,0x29,0x1E,
  // The firmware draws - and + as lines instead of storing them in its font.
  0x08,0x08,0x08,0x08,0x08,  0x08,0x08,0x7F,0x08,0x08,
];

function drawWord(word, scale) {
  let path = "";
  [...word].forEach((char, position) => {
    const glyph = FONT_CHARS.indexOf(char) * 5;
    for (let col = 0; col < 5; col++) {
      for (let row = 0; row < 7; row++) {
        if (FONT[glyph + col] & (1 << row)) {
          path += `M${position * 6 + col} ${row}h1v1h-1z`;
        }
      }
    }
  });

  const width = word.length * 6 - 1;
  const svgNamespace = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(svgNamespace, "svg");
  svg.setAttribute("viewBox", `0 0 ${width} 7`);
  svg.setAttribute("width", width * scale);
  svg.setAttribute("aria-hidden", "true");
  const shape = document.createElementNS(svgNamespace, "path");
  shape.setAttribute("d", path);
  svg.append(shape);
  return svg;
}

// Show text in the e-ink font. Older items may contain characters that font
// doesn't have, so show those as normal text to keep them readable.
function setText(element, text, scale) {
  if (!/^[A-Z0-9 +-]+$/.test(text)) {
    element.textContent = text;
    return;
  }

  const label = document.createElement("span");
  label.className = "sr-only";
  label.textContent = text;

  const wrapper = document.createElement("span");
  wrapper.className = "pixel-text";
  // A blank 6-pixel character, plus the 1-pixel gap after the previous letter.
  wrapper.style.columnGap = `${7 * scale}px`;
  wrapper.append(label);
  for (const word of text.split(" ").filter(Boolean)) {
    wrapper.append(drawWord(word, scale));
  }
  element.replaceChildren(wrapper);
}

// -----------------------------------------------------------------------------
// Screens
// -----------------------------------------------------------------------------
const $ = (id) => document.getElementById(id);
const titleElement = $("title");
const removeLabel = $("remove-label");
const statusElement = $("status");
const listView = $("list-view");
const listMessage = $("list-message");
const itemsElement = $("items");
const listButtons = $("list-buttons");
const leftButton = $("left-button");
const rightButton = $("right-button");
const addView = $("add-view");
const itemInput = $("item-input");

let mode = "list"; // "list", "remove" or "add"
let items = null; // null until the first successful load
let selectedId = null;
let busy = false;
let offline = false;
let errorMessage = "";

function renderStatus() {
  const text = [offline ? "OFFLINE" : "", errorMessage]
    .filter(Boolean)
    .join(" - ");
  if (statusElement.textContent !== text) statusElement.textContent = text;
}

function setError(message) {
  errorMessage = message;
  renderStatus();
}

function setBusy(value) {
  busy = value;
  itemInput.readOnly = value;
  for (const button of document.querySelectorAll("button")) {
    button.disabled = value;
  }
}

function renderSelection() {
  for (const button of itemsElement.querySelectorAll("button")) {
    button.setAttribute("aria-pressed", button.dataset.id === selectedId);
  }
}

function renderItems() {
  const focusedId = itemsElement.contains(document.activeElement)
    ? document.activeElement.dataset.id
    : null;

  listMessage.hidden = items !== null && items.length > 0;
  setText(listMessage, items === null ? "LOADING" : "LIST EMPTY", 3);

  itemsElement.replaceChildren(...(items || []).map((item) => {
    const removing = mode === "remove";
    const box = document.createElement(removing ? "button" : "div");
    box.className = "item";

    if (removing) {
      box.type = "button";
      box.disabled = busy;
      box.dataset.id = item.id;
      box.addEventListener("click", () => {
        selectedId = item.id;
        renderSelection();
      });
      const marker = document.createElement("span");
      marker.className = "marker";
      box.append(marker);
    }

    const text = document.createElement("span");
    text.className = "item-text";
    setText(text, item.text, 2);
    box.append(text);

    const row = document.createElement("li");
    row.append(box);
    return row;
  }));
  renderSelection();

  if (focusedId !== null) {
    [...itemsElement.querySelectorAll("button")]
      .find((button) => button.dataset.id === focusedId)
      ?.focus({ preventScroll: true });
  }
}

function setButton(button, text, label) {
  setText(button, text, 2);
  button.setAttribute("aria-label", label);
}

function setMode(newMode) {
  mode = newMode;
  selectedId = null;
  setError("");

  const adding = mode === "add";
  const removing = mode === "remove";
  setText(titleElement, adding ? "ADD ITEM" : "SHOPPING LIST", 3);
  removeLabel.hidden = !removing;
  listView.hidden = adding;
  listButtons.hidden = adding;
  addView.hidden = !adding;

  if (adding) {
    itemInput.value = "";
    itemInput.focus();
    return;
  }

  setButton(leftButton, removing ? "DELETE" : "-",
            removing ? "Delete" : "Remove an item");
  setButton(rightButton, removing ? "CANCEL" : "+",
            removing ? "Cancel" : "Add an item");
  renderItems();
}

// -----------------------------------------------------------------------------
// Server
// -----------------------------------------------------------------------------

// Resolves to { status, data }. Throws only if no complete response arrived.
async function callApi(path, body) {
  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), REQUEST_TIMEOUT_MS);
  const options = { cache: "no-store", signal: controller.signal };
  if (body) {
    options.method = "POST";
    options.headers = { "Content-Type": "application/json" };
    options.body = JSON.stringify(body);
  }

  let status, text;
  try {
    const response = await fetch(path, options);
    status = response.status;
    text = await response.text();
  } finally {
    clearTimeout(timer);
  }

  try {
    return { status, data: JSON.parse(text) };
  } catch {
    return { status, data: {} };
  }
}

let lastRequest = 0;
let lastFinishedRequest = 0;

async function refresh() {
  const request = ++lastRequest;
  let newItems = null;
  try {
    const { status, data } = await callApi("/api/list");
    if (status === 200 && Array.isArray(data.items)) newItems = data.items;
  } catch {
    // Handled below, along with unusable responses.
  }

  // A newer request has already finished, so this result is out of date.
  if (request < lastFinishedRequest) return;
  lastFinishedRequest = request;

  offline = newItems === null;
  renderStatus();
  if (offline || JSON.stringify(newItems) === JSON.stringify(items)) return;

  items = newItems;
  if (!items.some((item) => item.id === selectedId)) selectedId = null;
  renderItems();
}

async function poll() {
  if (!document.hidden) await refresh();
  setTimeout(poll, POLL_INTERVAL_MS);
}

// Sends a change. If it fails, shows why and returns false.
async function saveChange(path, body, okStatuses, unconfirmedMessage) {
  setError("");
  setBusy(true);
  try {
    const { status, data } = await callApi(path, body);
    if (okStatuses.includes(status)) return true;
    setError(data.error || "SERVER ERROR. TRY AGAIN.");
  } catch {
    // The server may have saved the change even though we got no reply.
    offline = true;
    setError(unconfirmedMessage);
  } finally {
    setBusy(false);
  }
  return false;
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------
function cleanText(text) {
  return text
    .replace(/\s/g, " ")
    .toUpperCase()
    .replace(/[^A-Z0-9 +-]/g, "")
    .slice(0, MAX_TEXT_LENGTH);
}

function cleanInput() {
  const cleaned = cleanText(itemInput.value);
  if (cleaned === itemInput.value) return;
  const beforeCursor = itemInput.value.slice(0, itemInput.selectionStart);
  const cursor = cleanText(beforeCursor).length;
  itemInput.value = cleaned;
  itemInput.setSelectionRange(cursor, cursor);
}

itemInput.addEventListener("input", (event) => {
  // Changing text while a phone keyboard is composing a word can duplicate it.
  if (!event.isComposing) cleanInput();
});
itemInput.addEventListener("compositionend", cleanInput);

addView.addEventListener("submit", async (event) => {
  event.preventDefault();
  if (busy) return;

  cleanInput();
  const text = itemInput.value.trim();
  if (text) {
    const saved = await saveChange(
      "/api/list/add", { text }, [201],
      "COULD NOT CONFIRM SAVE. CHECK THE LIST BEFORE TRYING AGAIN.");
    if (!saved) {
      refresh();
      return;
    }
  }
  setMode("list");
  rightButton.focus();
  refresh();
});

$("cancel-add-button").addEventListener("click", () => {
  setMode("list");
  rightButton.focus();
});

leftButton.addEventListener("click", async () => {
  if (mode === "list") {
    setMode("remove");
    return;
  }

  if (selectedId !== null) {
    // 404 means someone else already removed it.
    const removed = await saveChange(
      "/api/list/remove", { id: selectedId }, [200, 404],
      "COULD NOT CONFIRM DELETE. TRY AGAIN.");
    if (!removed) {
      refresh();
      return;
    }
  }
  setMode("list");
  leftButton.focus();
  refresh();
});

rightButton.addEventListener("click", () => {
  setMode(mode === "remove" ? "list" : "add");
});

document.addEventListener("visibilitychange", () => {
  if (!document.hidden) refresh();
});

for (const element of document.querySelectorAll("[data-scale]")) {
  setText(element, element.textContent, Number(element.dataset.scale));
}
setMode("list");
poll();
