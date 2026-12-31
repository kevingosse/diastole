// Starts the demo player in the background and uses it: through its control pipe, and with posted clicks and keys.
import { execFile, spawn } from 'node:child_process';
import fs from 'node:fs';
import net from 'node:net';
import path from 'node:path';
import { pokes, program, running, windows } from './system.mjs';

// For what has to come. Only a very busy PC needs that long, and how long it really took is what the tests print.
const kPatience = 30000;

// Not the player's usual one: whoever works with a running player shouldn't find these.
export const kApp = 'com.example.player-test';

export const sleep = ms => new Promise(done => setTimeout(done, ms));

export async function until(condition, ms, what) {
  for (const end = performance.now() + ms; ;) {
    const value = await condition();
    if (value) return value;
    if (performance.now() > end) throw new Error(`waited ${ms} ms for ${typeof what === 'function' ? what() : what}`);
    await sleep(10);
  }
}

export class App {
  #answers = [];  // who waits for the answer to a poke, the first one first
  constructor(bin, ...args) {
    this.bin = bin;
    this.events = [];  // what the app was told, one line each: "swapped <id> <json>"
    this.errors = '';
    this.process = spawn(program(bin, 'diastole-player'), ['--background', '--id', kApp, ...args], { stdio: [windows ? 'ignore' : 'pipe', 'pipe', 'pipe'], env: pokes(bin) });
    this.process.stdin?.on('error', () => {});  // the app is gone, and "exit" says so
    this.process.stderr.on('data', text => { this.errors += text; });
    let rest = '';
    this.process.stdout.setEncoding('utf8').on('data', text => {
      const lines = (rest + text).split('\n');
      rest = lines.pop();
      for (const line of lines) if (line.startsWith('poke ')) this.#answers.shift()?.(line.slice(5)); else this.events.push(line.trim());
    });
    this.exited = new Promise(done => this.process.on('exit', (code, signal) => { this.exitCode = code ?? signal; done(this.exitCode); }));
    this.exited.then(() => { for (const answer of this.#answers.splice(0)) answer('failed: the app is gone'); });
    this.announcement = path.join(running, `${kApp}.${this.process.pid}.json`);
  }

  // Waits for the first UI and returns what `info` says.
  async ready() {
    await until(() => this.exitCode !== undefined || fs.existsSync(this.announcement), kPatience, "the app's announcement");
    if (this.exitCode !== undefined) throw new Error(`the app ended with ${this.exitCode}: ${this.errors}`);
    this.pipe = await connect(JSON.parse(fs.readFileSync(this.announcement, 'utf8')).pipe);
    return until(async () => { const info = await this.ask('info'); return info.current && info; }, kPatience, 'the first UI');
  }

  // Sends a request. Throws if the app says no; refused() returns the error instead.
  async ask(op, fields = {}) {
    const answer = await this.pipe.send({ op, ...fields });
    if (!answer.ok) throw new Error(`${op}: ${answer.error}`);
    return answer;
  }
  async refused(op, fields = {}) {
    const answer = await this.pipe.send({ op, ...fields });
    return answer.ok ? 'it worked' : answer.error;
  }

  // What the UI on screen would hand over to the next one. The kit files the values of `$state` by component.
  async state() {
    const { state } = await this.ask('state');
    return state.values ? state.values['/App'] ?? {} : state;
  }

  // Until the UI has made something of what the user did, and drawn it. While the screens are off, that takes longer.
  async settle(ms = 150) {
    this.slow ??= (await this.ask('perf', { ms: 50 })).screensAsleep ?? false;
    await sleep(this.slow ? ms + 450 : ms);
  }

  // An event the app was told about, as { name, ...details }.
  async event(start) {
    const line = await until(() => this.events.find(e => e.startsWith(start)), kPatience, () => `the event "${start}". There were: ${this.events.join('; ') || 'none'}`);
    const [, id, json] = line.slice(line.startsWith('rolled back') ? 7 : 0).match(/^\S+ (\S*) (.*)$/);
    return { id, ...JSON.parse(json) };
  }

  // See native/poke.cpp and native/poke_mac.mm: click <x> <y>, double <x> <y>, key, press <name>, type <text>, leave, return, minimize, restore, close, shape. Returns what it says.
  async poke(...args) {
    if (!windows) {
      const said = await new Promise(done => { this.#answers.push(done); this.process.stdin.write(args.join(' ') + '\n'); });
      if (said.startsWith('failed') && args[0] !== 'close') throw new Error(`poke ${args.join(' ')}: ${said}`);
      return said;
    }
    return new Promise((done, fail) => execFile(program(this.bin, 'dia-poke'), [this.process.pid, ...args].map(String),
      (error, said, text) => error ? fail(new Error(`poke ${args.join(' ')}: ${text || error.message}`)) : done(said)));
  }

  // Like a crash: no chance to clean up.
  async kill() {
    if (this.exitCode === undefined) this.process.kill('SIGKILL');
    await this.exited;
    this.pipe?.close();
    fs.rmSync(this.announcement, { force: true });
  }
  // In good order.
  async close() {
    await this.poke('close');
    const code = await Promise.race([this.exited, sleep(5000).then(() => 'still running after 5 s')]);
    this.pipe?.close();
    return code;
  }
}

// One connection to a control pipe. send() returns the answer to a request, whatever order they come in.
export function connect(name) {
  return new Promise((done, fail) => {
    const waiting = new Map(), socket = net.connect(name);
    let rest = '', id = 0;
    socket.setEncoding('utf8').on('error', fail);
    socket.on('data', text => {
      const lines = (rest + text).split('\n');
      rest = lines.pop();
      for (const line of lines) {
        const answer = JSON.parse(line);
        waiting.get(answer.id)?.(answer);
        waiting.delete(answer.id);
      }
    });
    socket.on('close', () => { for (const answer of waiting.values()) answer({ ok: false, error: 'the pipe was closed' }); });
    socket.on('connect', () => done({
      send: message => new Promise(answer => { waiting.set(++id, answer); socket.write(JSON.stringify({ ...message, id }) + '\n'); }),
      raw: text => new Promise(answer => { waiting.set(null, answer); socket.write(text); }),
      close: () => socket.destroy(),
      socket,
    }));
  });
}
