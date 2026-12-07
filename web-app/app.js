"use strict";

const POLL_INTERVAL_MS = 3000;
const REQUEST_TIMEOUT_MS = 8000;
const MAX_TEXT_LENGTH = 27;

// -----------------------------------------------------------------------------
// Shared 5x7 e-ink font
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

  // - and +
  0x08,0x08,0x08,0x08,0x08,
  0x08,0x08,0x7F,0x08,0x08,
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

const galleryView = $("gallery-view");
const photosElement = $("photos");
const galleryMessage = $("gallery-message");
const photoForm = $("photo-form");
const photoInput = $("photo-input");

const pageButton = $("page-button");

let mode = "list";
let items = null;
let photos = null;
let selectedId = null;
let busy = false;
let offline = false;
let errorMessage = "";


function renderStatus() {
  const text = [
    offline ? "OFFLINE" : "",
    errorMessage
  ]
    .filter(Boolean)
    .join(" - ");

  if (statusElement.textContent !== text) {
    statusElement.textContent = text;
  }
}


function setError(message) {
  errorMessage = message;
  renderStatus();
}


function setBusy(value) {
  busy = value;
  itemInput.readOnly = value;
  photoInput.disabled = value;

  for (const button of document.querySelectorAll("button")) {
    button.disabled = value;
  }
}


function renderPhotos() {
  galleryMessage.hidden =
    photos !== null && photos.length > 0;

  setText(
    galleryMessage,
    photos === null ? "LOADING" : "GALLERY EMPTY",
    3
  );

  photosElement.replaceChildren(
    ...(photos || []).map((photo) => {
      const card = document.createElement("div");
      card.className = "photo-card";

      const image = document.createElement("img");
      image.src =
        `${photo.url}?v=${encodeURIComponent(photo.created_at)}`;
      image.alt = photo.name;

      card.append(image);
      return card;
    })
  );
}


function renderSelection() {
  for (const button of itemsElement.querySelectorAll("button")) {
    button.setAttribute(
      "aria-pressed",
      button.dataset.id === selectedId
    );
  }
}


function renderItems() {
  const focusedId = itemsElement.contains(document.activeElement)
    ? document.activeElement.dataset.id
    : null;

  listMessage.hidden =
    items !== null && items.length > 0;

  setText(
    listMessage,
    items === null ? "LOADING" : "LIST EMPTY",
    3
  );

  itemsElement.replaceChildren(
    ...(items || []).map((item) => {
      const removing = mode === "remove";

      const box = document.createElement(
        removing ? "button" : "div"
      );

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
    })
  );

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
  const gallery = mode === "gallery";

  setText(
    titleElement,
    adding
      ? "ADD ITEM"
      : gallery
        ? "PHOTO GALLERY"
        : "SHOPPING LIST",
    3
  );

  removeLabel.hidden = !removing;

  listView.hidden = adding || gallery;
  listButtons.hidden = adding || gallery;
  addView.hidden = !adding;
  galleryView.hidden = !gallery;

  pageButton.hidden = adding || removing;
  pageButton.textContent = gallery ? "<" : ">";

  pageButton.setAttribute(
    "aria-label",
    gallery
      ? "Open shopping list"
      : "Open photo gallery"
  );

  if (gallery) {
    photoForm.hidden = false;
    renderPhotos();
    refreshPhotos();
    return;
  }

  if (adding) {
    itemInput.value = "";
    itemInput.focus();
    return;
  }

  setButton(
    leftButton,
    removing ? "DELETE" : "-",
    removing ? "Delete" : "Remove an item"
  );

  setButton(
    rightButton,
    removing ? "CANCEL" : "+",
    removing ? "Cancel" : "Add an item"
  );

  renderItems();
}


// -----------------------------------------------------------------------------
// Server
// -----------------------------------------------------------------------------

async function callApi(path, body) {
  const controller = new AbortController();
  const timer = setTimeout(
    () => controller.abort(),
    REQUEST_TIMEOUT_MS
  );

  const options = {
    cache: "no-store",
    signal: controller.signal
  };

  if (body) {
    options.method = "POST";
    options.headers = {
      "Content-Type": "application/json"
    };
    options.body = JSON.stringify(body);
  }

  let status;
  let text;

  try {
    const response = await fetch(path, options);
    status = response.status;
    text = await response.text();
  } finally {
    clearTimeout(timer);
  }

  try {
    return {
      status,
      data: JSON.parse(text)
    };
  } catch {
    return {
      status,
      data: {}
    };
  }
}


let lastRequest = 0;
let lastFinishedRequest = 0;


async function refresh() {
  const request = ++lastRequest;
  let newItems = null;

  try {
    const { status, data } =
      await callApi("/api/list");

    if (
      status === 200 &&
      Array.isArray(data.items)
    ) {
      newItems = data.items;
    }
  } catch {
    // Handled below.
  }

  if (request < lastFinishedRequest) {
    return;
  }

  lastFinishedRequest = request;
  offline = newItems === null;
  renderStatus();

  if (
    offline ||
    JSON.stringify(newItems) === JSON.stringify(items)
  ) {
    return;
  }

  items = newItems;

  if (!items.some((item) => item.id === selectedId)) {
    selectedId = null;
  }

  renderItems();
}


async function refreshPhotos() {
  try {
    const { status, data } =
      await callApi("/api/photos");

    if (
      status === 200 &&
      Array.isArray(data.photos)
    ) {
      photos = data.photos;
      offline = false;

      renderStatus();
      renderPhotos();
      return;
    }
  } catch {
    // Handled below.
  }

  photos = null;
  offline = true;

  renderStatus();
  renderPhotos();
}


async function poll() {
  if (!document.hidden) {
    if (mode === "gallery") {
      await refreshPhotos();
    } else {
      await refresh();
    }
  }

  setTimeout(poll, POLL_INTERVAL_MS);
}


async function saveChange(
  path,
  body,
  okStatuses,
  unconfirmedMessage
) {
  setError("");
  setBusy(true);

  try {
    const { status, data } =
      await callApi(path, body);

    if (okStatuses.includes(status)) {
      return true;
    }

    setError(
      data.error || "SERVER ERROR. TRY AGAIN."
    );
  } catch {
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

  if (cleaned === itemInput.value) {
    return;
  }

  const beforeCursor =
    itemInput.value.slice(0, itemInput.selectionStart);

  const cursor =
    cleanText(beforeCursor).length;

  itemInput.value = cleaned;
  itemInput.setSelectionRange(cursor, cursor);
}


itemInput.addEventListener("input", (event) => {
  if (!event.isComposing) {
    cleanInput();
  }
});

itemInput.addEventListener(
  "compositionend",
  cleanInput
);


addView.addEventListener("submit", async (event) => {
  event.preventDefault();

  if (busy) {
    return;
  }

  cleanInput();

  const text = itemInput.value.trim();

  if (text) {
    const saved = await saveChange(
      "/api/list/add",
      { text },
      [201],
      "COULD NOT CONFIRM SAVE. CHECK THE LIST BEFORE TRYING AGAIN."
    );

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
    const removed = await saveChange(
      "/api/list/remove",
      { id: selectedId },
      [200, 404],
      "COULD NOT CONFIRM DELETE. TRY AGAIN."
    );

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
  setMode(
    mode === "remove"
      ? "list"
      : "add"
  );
});


pageButton.addEventListener("click", () => {
  setMode(
    mode === "gallery"
      ? "list"
      : "gallery"
  );
});


photoForm.addEventListener("submit", async (event) => {
  event.preventDefault();

  if (busy || !photoInput.files[0]) {
    return;
  }

  setError("");
  setBusy(true);

  const form = new FormData();
  form.append("photo", photoInput.files[0]);

  try {
    const response = await fetch(
      "/api/photos",
      {
        method: "POST",
        body: form
      }
    );

    const data = await response.json();

    if (response.status !== 201) {
      setError(
        data.error || "PHOTO UPLOAD FAILED."
      );
    } else {
      photoInput.value = "";
      await refreshPhotos();
    }
  } catch {
    offline = true;
    setError(
      "COULD NOT UPLOAD PHOTO. TRY AGAIN."
    );
  } finally {
    setBusy(false);
  }
});


document.addEventListener("visibilitychange", () => {
  if (!document.hidden) {
    if (mode === "gallery") {
      refreshPhotos();
    } else {
      refresh();
    }
  }
});


for (const element of document.querySelectorAll("[data-scale]")) {
  setText(
    element,
    element.textContent,
    Number(element.dataset.scale)
  );
}

setMode("list");
poll();