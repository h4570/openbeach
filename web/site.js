// The site's page logic (docs/architecture/browser-build.md, "Site"), loaded by index.html. The game script
// (OpenBeach.js, with browser_files.js as its pre-js) is added only once OPFS holds packs/base: its preRun takes the
// tab's Web Lock and copies the pack at once, so loading it without a pack would end in an error and keep the lock. Without
// a pack (or with ?import in the URL) the page shows the importer's picker, runs import_worker.js on the picked folder or
// disc image and then adds the game script. An import never starts once the game script is in: the worker replaces
// packs/base, which the game reads. web/site_check.cjs runs this file under Node against a fake DOM, OPFS and Worker.
"use strict";

// Absolute paths: the page is also served at /pl/, /de/ and so on.
const kGameScript = "/OpenBeach.js";
const kImportWorker = "/import_worker.js";
const kLanguageNames = {en: "English", fr: "Français", it: "Italiano", de: "Deutsch", es: "Español", pl: "Polski"};
const kLayers = ["import", "loading", "start", "ended", "failed"];

const element = (id) => document.getElementById(id);

// `null` is the running game: the page gives the frame the tab and shows the canvas.
function show(id) {
    const ready = id === "start";
    const wasReady = !element("start").hidden;
    // A visitor who followed #play should see the controls move up. Leave readers further down the page alone.
    const atPanel = ready && !wasReady && globalThis.scrollY > 0 && element("play").getBoundingClientRect().bottom > 0;
    // Keep keyboard and reading order in sync with the banner. Leave the canvas in its frame.
    if (ready !== wasReady) {
        element("banner-content").appendChild(element(ready ? "start" : "intro"));
        element("screen").appendChild(element(ready ? "intro" : "start"));
    }
    for (const layer of kLayers) element(layer).hidden = layer !== id;
    const playing = id === null;
    document.body.classList.toggle("playing", playing);
    element("game-bar").hidden = !playing;
    if (atPanel) {
        element("start").scrollIntoView({block: "center"});
        if (document.activeElement === element("play")) element("start-button").focus();
    }
}

// ---- The page's language ----------------------------------------------------------------------------------------------

const kPageLanguageKey = "openbeach-page-language";
let pageLanguage = "en";

// A language page (<html data-fixed-language>) is in its own language whatever the browser or an earlier choice says: the
// address, the text a search engine indexes and what the player sees must agree. The root page takes a stored choice, else the
// browser's first language the page has, else English. Storage can be blocked: the page then only forgets.
function readStoredLanguage() {
    try {
        return localStorage.getItem(kPageLanguageKey);
    } catch (error) {
        return null;
    }
}

function choosePageLanguage() {
    const root = document.documentElement;
    if (root.dataset && root.dataset.fixedLanguage !== undefined && kLanguages.includes(root.lang)) return root.lang;
    const stored = readStoredLanguage();
    if (kLanguages.includes(stored)) return stored;
    const wanted = navigator.languages && navigator.languages.length > 0 ? navigator.languages : [navigator.language];
    return wanted.map(browserLanguage).find((code) => kLanguages.includes(code)) || "en";
}

function text(key, slots = {}) {
    return kSiteTexts[pageLanguage][key].replace(/\{(\w+)\}/g, (slot, name) => slots[name]);
}

// Dynamic lines remember how they were made, so a language change retells them.
const shownLines = new Map();
function setLine(id, key, slots) {
    shownLines.set(id, {key, slots});
    element(id).textContent = text(key, slots);
}

function clearLine(id) {
    shownLines.delete(id);
    element(id).textContent = "";
}

// Texts mark emphasis as **bold**. Nodes are built, never parsed as HTML, so a translation cannot inject markup.
function setRichText(node, value) {
    if (!value.includes("**")) {
        node.textContent = value;
        return;
    }
    node.replaceChildren(...value.split("**").map((part, i) => {
        if (i % 2 === 0) return part;
        const strong = document.createElement("strong");
        strong.textContent = part;
        return strong;
    }));
}

// Where the site keeps a language's page.
const languagePath = (code) => (code === "en" ? "/" : `/${code}/`);

function applyPageLanguage(code) {
    pageLanguage = code;
    document.documentElement.lang = code;
    document.title = kSiteTexts[code].title;
    for (const link of document.querySelectorAll("a[data-guide]")) link.href = languagePath(code) + "windows-11/";
    for (const node of document.querySelectorAll("[data-t]")) setRichText(node, text(node.dataset.t));
    for (const node of document.querySelectorAll("[data-alt]")) node.alt = text(node.dataset.alt);
    for (const [id, {key, slots}] of shownLines) element(id).textContent = text(key, slots);
    if (lastProgress) showProgress(lastProgress);
}

function fillPageLanguages() {
    const select = element("site-language");
    select.replaceChildren(...kLanguages.map((code) => {
        const option = document.createElement("option");
        option.value = code;
        option.textContent = kLanguageNames[code];
        return option;
    }));
    select.value = pageLanguage;
    select.addEventListener("change", (event) => {
        applyPageLanguage(event.target.value);
        // The address follows the text, on the site's own pages (not on a dev server's).
        if (/^\/(?:[a-z]{2}\/)?$/.test(location.pathname)) history.replaceState(null, "", languagePath(event.target.value) + location.search);
        try {
            localStorage.setItem(kPageLanguageKey, event.target.value);
        } catch (error) {
            // Blocked storage: the choice lasts until the page closes.
        }
    });
}

// Offer the hint once per tab. Hover and focus keep it open until the visitor leaves or dismisses it.
function wireStarTip() {
    const repository = element("repository");
    const link = element("github");
    const tip = element("star-tip");
    if (!repository || !link || !tip) return;
    const seenKey = "openbeach-star-tip";
    let timer;
    function hide() {
        clearTimeout(timer);
        tip.hidden = true;
    }
    function reveal(automatic = false) {
        clearTimeout(timer);
        try {
            if (automatic && sessionStorage.getItem(seenKey)) return;
            sessionStorage.setItem(seenKey, "1");
        } catch (error) {
            // Without session storage we cannot limit automatic reminders.
            if (automatic) return;
        }
        tip.hidden = false;
        if (automatic) timer = setTimeout(hide, 6000);
    }
    repository.addEventListener("pointerenter", (event) => {
        if (event.pointerType === "mouse") reveal();
    });
    repository.addEventListener("pointerleave", () => {
        if (document.activeElement !== link) hide();
    });
    link.addEventListener("focus", () => reveal());
    link.addEventListener("blur", hide);
    link.addEventListener("click", hide);
    document.addEventListener("keydown", (event) => {
        if (!tip.hidden && event.key === "Escape") hide();
    });
    document.addEventListener("pointerdown", (event) => {
        if (!tip.hidden && !repository.contains(event.target)) hide();
    });
    timer = setTimeout(() => {
        if (!document.hidden && !document.body.classList.contains("playing") && !globalThis.scrollY) reveal(true);
    }, 4000);
}

async function hasPack() {
    let dir = await navigator.storage.getDirectory();
    try {
        for (const part of ["packs", "base"]) dir = await dir.getDirectoryHandle(part);
        return true;
    } catch (error) {
        if (error && error.name === "NotFoundError") return false;
        throw error;
    }
}

let gameAdded = false;

function addGame() {
    if (gameAdded) return;
    gameAdded = true;
    setLine("loading-text", "loadingFiles");
    show("loading");
    const script = document.createElement("script");
    script.src = kGameScript;
    script.async = true;
    document.body.appendChild(script);
}

// The share of a whole import per step (importer/src/import.cpp, then the worker's "storing"), measured roughly on a full copy.
const kStepWeights = {sounds: 12, images: 8, media: 8, maps: 10, sprites: 40, storing: 12};
const stepWeight = (step) => kStepWeights[step] || 1;
const kTotalWeight = kStepNames.reduce((sum, step) => sum + stepWeight(step), 0);

let lastProgress = null;

// The main bar counts the whole import; the second bar shows only inside a long step (done/total).
function showProgress(progress) {
    const {step, done, total} = progress;
    lastProgress = progress;
    const index = kStepNames.indexOf(step);
    const fraction = total > 0 ? done / total : 0;
    const before = kStepNames.slice(0, Math.max(index, 0)).reduce((sum, name) => sum + stepWeight(name), 0);
    const share = (before + (index >= 0 ? stepWeight(step) * fraction : 0)) / kTotalWeight;
    const name = index >= 0 ? kSiteTexts[pageLanguage].steps[index] : step;
    element("import-main").max = 1;
    element("import-main").value = share;
    element("import-percent").textContent = Math.floor(share * 100) + "%";
    element("import-step").textContent = text("stepOf", {step: index + 1, total: kStepNames.length, name});
    element("import-sub").hidden = !(total > 0);
    element("import-status").textContent = name;
    element("import-count").textContent = total > 0 ? done + " / " + total : "";
    element("import-progress").max = total > 0 ? total : 1;
    element("import-progress").value = total > 0 ? done : 0;
}

// Diagnostic for a stalled import: the worker's time per report against the page's time on receipt, with
// visibility and focus. Read it from the console as `oblImportTrace` (also logged with console.debug).
const importTrace = (globalThis.oblImportTrace = []);
function traceProgress({step, done, total, at}) {
    const entry = {
        step, done, total,
        worker: at,
        page: Date.now(),
        visibility: document.visibilityState,
        focus: document.hasFocus ? document.hasFocus() : null,
    };
    importTrace.push(entry);
    console.debug("import progress", JSON.stringify(entry));
}

let importRunning = false;

// The bars replace the drop zone while an import runs, and an error brings it back with the message.
function setImporting(running) {
    importRunning = running;
    element("drop").hidden = running;
    element("import-bars").hidden = !running;
    element("import-iso").disabled = running;
    element("import-folder").disabled = running;
    if (!running) lastProgress = null;
}

// Asks the browser to keep the converted pack from eviction; a refusal is harmless, the pack is only re-importable then.
function requestPersistence() {
    if (navigator.storage && navigator.storage.persist) navigator.storage.persist().catch(() => {});
}

function runImport(request) {
    if (gameAdded || importRunning) return;
    setImporting(true);
    clearLine("drop-status");
    requestPersistence();
    element("import-step").textContent = text("starting");
    const worker = new Worker(kImportWorker);
    const fail = (message) => {
        worker.terminate();
        setImporting(false);
        setLine("drop-status", "failed", {message});
    };
    worker.onmessage = (event) => {
        const message = event.data;
        if (message.type === "progress") {
            traceProgress(message);
            showProgress(message);
        } else if (message.type === "done") {
            worker.terminate();
            importedNow = true;
            // ?import has done its work: left in the address, every later reload would open the importer again.
            history.replaceState(null, "", location.pathname);
            addGame();
        } else if (message.type === "error") {
            fail(message.message);
        }
    };
    worker.onerror = (event) => fail(event.message || "the import worker did not start");
    worker.postMessage(request);
}

let importedNow = false;

element("import-folder").addEventListener("change", (event) => {
    const files = Array.from(event.target.files || []);
    if (files.length > 0) runImport({source: "files", files});
});

element("import-iso").addEventListener("change", (event) => {
    const image = event.target.files && event.target.files[0];
    if (image) runImport({source: "iso", image});
});

// ---- Drag and drop ------------------------------------------------------------------------------------------------------

const entryFile = (entry) => new Promise((resolve, reject) => entry.file(resolve, reject));

// readEntries gives a directory in batches; an empty batch ends it.
async function directoryEntries(directory) {
    const reader = directory.createReader();
    const entries = [];
    for (;;) {
        const batch = await new Promise((resolve, reject) => reader.readEntries(resolve, reject));
        if (batch.length === 0) return entries;
        entries.push(...batch);
    }
}

// Every file under a dropped folder, with the path a picked folder would give it.
async function collectFiles(entry, files, paths) {
    if (entry.isDirectory) {
        for (const child of await directoryEntries(entry)) await collectFiles(child, files, paths);
    } else {
        files.push(await entryFile(entry));
        paths.push(entry.fullPath.replace(/^\/+/, ""));
    }
}

async function runDrop(entries) {
    const folder = entries.find((entry) => entry.isDirectory);
    const image = entries.find((entry) => entry.isFile && /\.iso$/i.test(entry.name));
    if (image) {
        runImport({source: "iso", image: await entryFile(image)});
    } else if (folder) {
        const files = [];
        const paths = [];
        await collectFiles(folder, files, paths);
        runImport({source: "files", files, paths});
    } else {
        setLine("drop-status", "dropWrong");
    }
}

const dropZone = element("drop");
for (const type of ["dragenter", "dragover"]) {
    dropZone.addEventListener(type, (event) => {
        event.preventDefault();
        if (!importRunning) dropZone.classList.add("over");
    });
}
dropZone.addEventListener("dragleave", () => dropZone.classList.remove("over"));
dropZone.addEventListener("drop", (event) => {
    event.preventDefault();
    dropZone.classList.remove("over");
    if (importRunning) return;
    // The list is valid only during this event, so the entries are taken before anything waits.
    const entries = Array.from(event.dataTransfer.items || []).map((item) => item.webkitGetAsEntry()).filter(Boolean);
    return runDrop(entries).catch((error) => setLine("drop-status", "failed", {message: error.message}));
});

// Module.importSaves (browser_files.js) writes to OPFS; the game copied its files already, so a reload starts it on them.
element("import-saves").addEventListener("change", async (event) => {
    const file = event.target.files && event.target.files[0];
    if (!file) return;
    try {
        const count = await Module.importSaves(await file.text());
        setLine("start-status", "savesImported", {count});
        location.reload();
    } catch (error) {
        setLine("start-status", "cannotImportSaves", {message: error.message});
    }
});

// The canvas keeps the aspect of its pixel size (SDL resizes it with the game's resolution); index.html's CSS fits the
// largest box of that aspect into the tab, so a 16:9 game is not stretched into 4:3 and the pointer keeps hitting where
// it points (SDL maps the mouse through the box).
function fitCanvas() {
    const canvas = element("canvas");
    if (canvas.width > 0 && canvas.height > 0) canvas.style.setProperty("--aspect", String(canvas.width / canvas.height));
}

fitCanvas();
if (typeof MutationObserver !== "undefined") {
    new MutationObserver(fitCanvas).observe(element("canvas"), {attributes: true, attributeFilter: ["width", "height"]});
}

// The CSS keeps a fixed height beside the game for the frame and its bar, enough for a bar of one line. Beside a narrow
// game the bar's notes wrap and need more, so the page measures what really stands beside the canvas and the CSS takes
// the larger of the two. A taller bar only narrows the game, which keeps the notes wrapped, so this settles at once. A
// touch screen keeps its CSS heights: on a phone on its side the keys stand beside the game, and a smaller game would
// only measure more room beside it and shrink again.
function fitChrome() {
    const canvas = element("canvas");
    if (matchMedia("(pointer: coarse)").matches) {
        canvas.style.removeProperty("--chrome-fit");
        return;
    }
    if (!document.body.classList.contains("playing") || document.body.classList.contains("fs")) return;
    const room = document.querySelector(".page").offsetHeight - canvas.offsetHeight;
    canvas.style.setProperty("--chrome-fit", `${Math.ceil(room)}px`);
}

// Resizing the canvas also changes the observed page. Write on the next frame, outside the observer's delivery cycle.
if (typeof ResizeObserver !== "undefined") {
    new ResizeObserver(() => requestAnimationFrame(fitChrome)).observe(document.querySelector(".page"));
}

// A right drag locks the pointer, so the map keeps moving past the tab's edge and the release stays in the page, where the
// canvas swallows the context menu; outside the tab it would open the menu of whatever is under the pointer. A browser
// grants the lock only inside the press's own event and the game starts a drag a frame later, so the page asks for it.
function lockPointerForRightDrag() {
    const canvas = element("canvas");
    let held = false;
    canvas.addEventListener("pointerdown", (event) => {
        if (event.button !== 2 || event.pointerType !== "mouse") return;
        held = true;
        const lock = canvas.requestPointerLock();
        if (lock && lock.catch) lock.catch(() => {}); // refused: the game drags by the visible pointer
    });
    const release = (event) => {
        held = held && (event.buttons & 2) !== 0;
        if (!held && document.pointerLockElement === canvas) document.exitPointerLock();
    };
    canvas.addEventListener("pointerup", release);
    canvas.addEventListener("pointermove", release);
    // A quick click can end before the browser grants the lock.
    document.addEventListener("pointerlockchange", () => {
        if (!held && document.pointerLockElement === canvas) document.exitPointerLock();
    });
}

lockPointerForRightDrag();

// The map scrolls when the game's cursor reaches the picture's edge. In fullscreen the screen edge stops the mouse, but a
// game of another shape than the screen leaves a black bar between the two, the pointer is off the canvas there and SDL
// has no position. A mouse pressed against the screen's edge is moved onto the canvas's matching edge for SDL, as the
// desktop game does with its own bars (display_geometry.h); anywhere else in a bar it stays off the game.
function forwardScreenEdge() {
    const canvas = element("canvas");
    let forwarded = false; // SDL holds a moved position; leaving the edge takes it away again
    const send = (type, event, x, y) => canvas.dispatchEvent(new PointerEvent(type, {
        clientX: x, clientY: y, pointerType: "mouse", pointerId: event.pointerId, isPrimary: true, buttons: event.buttons,
    }));
    document.addEventListener("pointermove", (event) => {
        if (event.pointerType !== "mouse" || event.target === canvas || document.pointerLockElement) {
            forwarded = false;
            return;
        }
        const rect = canvas.getBoundingClientRect();
        const fullscreen = Boolean(document.fullscreenElement || document.webkitFullscreenElement);
        // Fractional pixels: with a scaled screen the last device pixel is less than one CSS pixel from the edge.
        const atLeft = event.clientX < 1, atRight = event.clientX > globalThis.innerWidth - 2;
        const atTop = event.clientY < 1, atBottom = event.clientY > globalThis.innerHeight - 2;
        const x = atLeft ? rect.left : atRight ? rect.right - 0.5 : event.clientX;
        const y = atTop ? rect.top : atBottom ? rect.bottom - 0.5 : event.clientY;
        // Only the edge of a bar moves: the other coordinate has to lie on the picture already.
        const onPicture = x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
        if (fullscreen && rect.width > 0 && rect.height > 0 && (atLeft || atRight || atTop || atBottom) && onPicture) {
            send("pointermove", event, x, y);
            forwarded = true;
        } else if (forwarded) {
            send("pointerleave", event, event.clientX, event.clientY);
            forwarded = false;
        }
    });
}

forwardScreenEdge();

// Space turns what is being placed and Esc leaves the mode, but a touch screen has no keyboard: the page's two buttons send the
// keys to the canvas as typed (SDL listens on the window, which the event reaches). A key is down while the button is.
function wireTouchKeys() {
    const canvas = element("canvas");
    for (const id of ["key-space", "key-escape"]) {
        const button = element(id);
        let down = false;
        const send = (type) => canvas.dispatchEvent(new KeyboardEvent(type, {
            code: button.dataset.code, key: button.dataset.key, bubbles: true, cancelable: true,
        }));
        button.addEventListener("pointerdown", (event) => {
            event.preventDefault(); // no focus, no click, no text selection
            if (!down) send("keydown");
            down = true;
        });
        const release = () => {
            if (down) send("keyup");
            down = false;
        };
        for (const type of ["pointerup", "pointercancel", "pointerleave"]) button.addEventListener(type, release);
    }
}

wireTouchKeys();

// Default resolutions picked for the first start, smallest first. 640x480 is left out (small bottom bar), and anything
// above 1920x1080 is left to Options so the fixed-pixel GUI stays readable and software rendering stays fast.
const kResolutions = [[800, 600], [1024, 768], [1280, 720], [1280, 960], [1600, 900], [1920, 1080]];
// The GUI has a fixed pixel size, so a resolution near the tab's own size leaves its text small.
const kMinResolutionScale = 1.15;

// The size that fills the tab best while the picture stays at least kMinResolutionScale screen pixels per game pixel and
// no smaller than the tab's own pixels. `width` and `height` are the tab's CSS pixels, which follow the system's scaling.
function resolutionForTab(width, height, pixelRatio) {
    const minScale = Math.max(1, kMinResolutionScale / pixelRatio);
    let best = kResolutions[0];
    let bestArea = 0;
    for (const size of kResolutions) {
        const scale = Math.min(width / size[0], height / size[1]);
        const area = scale * size[0] * scale * size[1];
        if (scale >= minScale && area >= bestArea * 0.999) { // equal boxes: the larger size is sharper
            best = size;
            bestArea = area;
        }
    }
    return best;
}

// The first start picks a resolution for the tab; afterwards the INI holds the player's.
async function seedResolution() {
    if (!(globalThis.innerWidth > 0 && globalThis.innerHeight > 0)) return;
    const size = resolutionForTab(globalThis.innerWidth, globalThis.innerHeight, globalThis.devicePixelRatio || 1);
    const settings = Module.readSettings();
    const seeded = withDefaultResolution(settings, size[0], size[1]);
    if (seeded !== settings) await Module.writeSettings(seeded);
}

// The start layer's language select: the pack's text tables, showing the language BeachLife.ini names. A change rewrites the
// INI before main reads it (the click starts main), so texts and layouts follow it. Without the pack's tables it stays hidden.
async function fillStartLanguages() {
    const select = element("start-language");
    const codes = (await Module.packLanguages()).filter((code) => kLanguages.includes(code));
    element("start-language-row").hidden = codes.length === 0;
    select.disabled = codes.length < 2; // shown anyway: the note says why a one-language edition has no choice
    select.replaceChildren(...codes.map((code) => {
        const option = document.createElement("option");
        option.value = code;
        option.textContent = kLanguageNames[code];
        return option;
    }));
    // Right after an import the game follows the page when the copy has its language; later the player's choice stays.
    if (importedNow && codes.includes(pageLanguage)) await Module.writeSettings(withLanguage(Module.readSettings(), pageLanguage));
    importedNow = false;
    const current = languageOfIni(Module.readSettings());
    select.value = codes.includes(current) ? current : codes.includes(pageLanguage) ? pageLanguage : codes[0] || "";
}

element("start-language").addEventListener("change", async (event) => {
    try {
        await Module.writeSettings(withLanguage(Module.readSettings(), event.target.value));
    } catch (error) {
        setLine("start-status", "cannotChange", {message: error.message});
    }
});

// The log of the run before this page load (browser_files.js keeps it in OPFS logs/previous.log), for a bug report after
// a game that froze or crashed: the start layer offers it when there is one.
async function offerPreviousLog() {
    element("previous-log").hidden = !(await Module.hasPreviousLog());
}

element("previous-log").addEventListener("click", () => {
    Module.downloadPreviousLog().catch((error) => setLine("start-status", "cannotDownloadLog", {message: error.message}));
});

element("start-button").addEventListener("click", () => {
    show(null);
    element("canvas").focus();
    Module.startGame(); // main runs inside this click, so SDL's AudioContext starts unsuspended
});

// The page goes fullscreen, not the canvas: SDL takes a fullscreen element that is its canvas for a fullscreen window and
// sizes the canvas to the screen, so the game would be resampled again and keep the wrong size after leaving. The CSS fits
// the canvas into the bigger tab as into any other, and the touch keys and the bar stay beside it.
element("fullscreen").addEventListener("click", () => {
    const request = document.documentElement.requestFullscreen();
    if (request && request.catch) request.catch(() => {}); // refused: the game stays in its frame
});

element("exit-fullscreen").addEventListener("click", () => {
    const exit = document.exitFullscreen ? document.exitFullscreen() : document.webkitExitFullscreen && document.webkitExitFullscreen();
    if (exit && exit.catch) exit.catch(() => {});
});

// In fullscreen the frame, its bar and the page's padding are only in the way: `fs` lets the CSS give the canvas the whole
// screen and float the touch keys over it. The browser leaves fullscreen itself (back gesture, Esc), so the class follows it.
function syncFullscreen() {
    document.body.classList.toggle("fs", Boolean(document.fullscreenElement || document.webkitFullscreenElement));
}
document.addEventListener("fullscreenchange", syncFullscreen);
document.addEventListener("webkitfullscreenchange", syncFullscreen);

var Module = {
    canvas: element("canvas"),
    onGameFilesReady() {
        // The layer shows even if the language list cannot be read: the game then starts in the INI's language.
        fillStartLanguages().catch((error) => console.error("start language: " + error.message))
            .then(seedResolution).catch((error) => console.error("start resolution: " + error.message))
            .then(offerPreviousLog).catch((error) => console.error("previous log: " + error.message))
            .then(() => show("start"));
    },
    onGameFilesError(error) {
        setLine("loading-text", "cannotLoad", {message: error.message});
        show("loading");
    },
    onFlushError(error) {
        console.error("saves not stored: " + error.message);
    },
    onGameEnded() {
        element("canvas").hidden = true;
        show("ended");
    },
    // The game stopped for good: the layer names the cause and offers the log for a bug report.
    onGameFailed({kind, message}) {
        element("canvas").hidden = true;
        if (kind === "stalled") setLine("failed-reason", "failedStalled");
        else setLine("failed-reason", "failedReason", {message});
        show("failed");
    },
};

async function startSite() {
    if (!navigator.storage || !navigator.storage.getDirectory) {
        setLine("drop-status", "noOpfs");
        element("import-iso").disabled = true;
        element("import-folder").disabled = true;
        importRunning = true; // nothing can be stored, so a drop starts nothing either
        show("import");
        return;
    }
    const forceImport = new URLSearchParams(location.search).has("import");
    if (!forceImport && (await hasPack())) {
        addGame();
    } else {
        show("import");
    }
}

// The check awaits this.
applyPageLanguage(choosePageLanguage());
fillPageLanguages();
wireStarTip();
var siteStarted = startSite().catch((error) => {
    setLine("drop-status", "storageError", {message: error.message});
    show("import");
});
