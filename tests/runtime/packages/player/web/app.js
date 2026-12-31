// A plain player: shows the app's data, keeps the filter text, the scroll position and a count of UIs so far.
"use strict";
const $ = id => document.getElementById(id);
let generation = 1;

function showTracks() {
  const filter = $("filter").value.toLowerCase();
  $("tracks").replaceChildren(...dia.data.tracks.filter(t => (t.title + t.artist).toLowerCase().includes(filter)).map(t => {
    const row = document.createElement("li"), title = document.createElement("span"), like = document.createElement("button");
    row.className = t.id === dia.data.currentId ? "current" : "";
    row.ondblclick = () => dia.call("play", t.id);
    title.textContent = `${t.title}, ${t.artist}`;
    like.textContent = t.liked ? "♥" : "♡";
    like.onclick = () => dia.call("toggleLike", t.id);
    row.append(title, like);
    return row;
  }));
}

function showCurrent() {
  const current = dia.data.tracks.find(t => t.id === dia.data.currentId);
  $("title").textContent = current?.title ?? "Nothing playing";
  $("artist").textContent = current?.artist ?? "";
  $("toggle").textContent = dia.data.playing ? "Pause" : "Play";
}

function showTime() { $("time").textContent = dia.data.positionSec.toFixed(1) + " s"; }

function drawSpectrum() {
  const g = $("spectrum").getContext("2d"), values = dia.streams.spectrum;
  g.clearRect(0, 0, 480, 60);
  g.fillStyle = "white";
  if (values) for (let i = 0; i < values.length; i++) g.fillRect(i * 10, 60 - values[i] * 60, 8, values[i] * 60);
  if (dia.data.playing) requestAnimationFrame(drawSpectrum);
}

dia.run({
  mount(state) {
    if (state) {
      generation = state.generation + 1;
      $("filter").value = state.filter;
    }
    $("generation").textContent = "UI " + generation;
    $("toggle").onclick = () => dia.call(dia.data.playing ? "pause" : "play");
    $("next").onclick = () => dia.call("next");
    $("filter").oninput = showTracks;
    showTracks();
    showCurrent();
    showTime();
    if (state) $("tracks").scrollTop = state.scroll;
    requestAnimationFrame(drawSpectrum);
  },
  changed(name) {
    if (name === "positionSec") return showTime();
    if (name === "tracks" || name === "currentId") showTracks();
    if (name === "playing" && dia.data.playing) requestAnimationFrame(drawSpectrum);
    showCurrent();
  },
  // `seen` lets a test compare what the UI holds with what the app holds.
  keep: () => ({ generation, filter: $("filter").value, scroll: $("tracks").scrollTop, seen: dia.data }),
});
