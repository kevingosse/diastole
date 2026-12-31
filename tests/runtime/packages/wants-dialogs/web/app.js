// With a click, a page may ask for more than without. Every click on the button tries the next way out of the window.
// Only for the invisible desktop: if one of them worked, it would disturb whoever sits in front of the PC.
"use strict";
const $ = id => document.getElementById(id);
const make = (tag, properties) => document.body.appendChild(Object.assign(document.createElement(tag), properties));

const attempts = {
  "file": () => $("file").click(),
  "file with showPicker": () => $("file").showPicker(),
  "folder": () => $("folder").click(),
  "file from a frame": () => {
    const inner = make("iframe").contentDocument;
    inner.body.append(Object.assign(inner.createElement("input"), { type: "file", id: "inner" }));
    inner.getElementById("inner").click();
  },
  "showOpenFilePicker": () => showOpenFilePicker(),
  "showSaveFilePicker": () => showSaveFilePicker(),
  "download": () => make("a", { href: URL.createObjectURL(new Blob(["x"])), download: "x.txt" }).click(),
  "window": () => { if (!open("about:blank")) throw 0; },
  "window by link": () => make("a", { href: "/web/index.html", target: "_blank" }).click(),
  "print": () => print(),
  "alert": () => alert("Hello"),
  "full screen": () => document.documentElement.requestFullscreen(),
  "window on top": () => documentPictureInPicture.requestWindow(),
  "color of the screen": () => new EyeDropper().open(),
  "screen": () => navigator.mediaDevices.getDisplayMedia(),
  "mouse": () => document.body.requestPointerLock(),
  "other program": () => { location.href = "diastole-test:open"; },
  "clipboard": () => navigator.clipboard.readText(),
  "Bluetooth": () => navigator.bluetooth.requestDevice({ acceptAllDevices: true }),
  "USB": () => navigator.usb.requestDevice({ filters: [] }),
  "serial port": () => navigator.serial.requestPort(),
};

const names = Object.keys(attempts), results = {};
$("button").onclick = async () => {
  const name = names.shift();
  if (!name) return;
  results[name] = "nothing happened";
  try {
    const value = await attempts[name]();
    if (value !== undefined) results[name] = "WORKED: " + value;
  } catch { results[name] = "blocked"; }
};
// What the host may ask for: how many are left, whether a click counts, and the results.
window.test = { left: () => names.length, results };
dia.run({ mount() {} });
