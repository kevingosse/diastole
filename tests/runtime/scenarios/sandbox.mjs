// A UI that wants out: the page tells what it could do, and a listener on this PC tells whether anything arrived.
import dgram from 'node:dgram';
import net from 'node:net';
import { until } from '../lib/app.mjs';

// Listens for both on one port. Windows keeps ports for itself, a hundred in a row and not the same ones for TCP and UDP.
// So it tries them here and there, because Windows' own choice is always the one after the last.
async function listen(knocks) {
  for (let i = 0; i < 200; i++) {
    const port = 20000 + Math.floor(Math.random() * 45000);
    const tcp = net.createServer(socket => { knocks.push('tcp'); socket.once('data', d => { knocks.push(d.toString('latin1').split('\n')[0]); socket.destroy(); }).on('error', () => {}); });
    if (!await new Promise(done => tcp.on('error', () => done(false)).listen(port, '127.0.0.1', () => done(true)))) continue;
    const udp = dgram.createSocket('udp4').on('message', () => knocks.push('udp'));
    if (await new Promise(done => udp.on('error', () => done(false)).bind(port, '127.0.0.1', () => done(true)))) return { tcp, udp, port };
    udp.close();
    tcp.close();
  }
  throw new Error('no port works for both TCP and UDP');
}

export const only = ['web'];

export default async function (t) {
  const knocks = [], { tcp, udp, port } = await listen(knocks);
  try {
    // The listener does hear those who may knock.
    await new Promise(done => net.connect(port, '127.0.0.1', function () { this.destroy(); done(); }));
    await until(() => knocks.length, 10000, 'our own knock');
    knocks.length = 0;

    const app = await t.app();
    const push = await app.ask('push', { path: t.package('escapes', { port }) });
    t.equal(push.result, 'swapped', 'escapes');
    const state = await until(async () => { const { state } = await app.ask('state'); return state.finished && state; }, 30000, 'all attempts');
    for (const [name, result] of Object.entries(state.results)) t.equal(result, 'blocked', name);
    t.equal(knocks, [], 'what arrived at the listener');
    t.note(`${Object.keys(state.results).length} attempts with a result and 19 silent ones: all blocked, nothing arrived at the listener`);
    t.equal((await app.ask('info')).current.id, push.package, 'the UI is still there');
    t.equal((await app.ask('data')).data.volume, 0.72, 'the app is fine');
  } finally {
    tcp.close();
    udp.close();
  }
}
