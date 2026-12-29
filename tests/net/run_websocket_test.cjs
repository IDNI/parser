// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md
'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {spawn, spawnSync} = require('node:child_process');

const modes = [
    'echo', 'binary', 'early', 'immediate-close', 'queued-limits',
    'exact', 'oversize', 'utf8-limit', 'timeout', 'refused',
    'upgrade-refusal', 'close-no-answer', 'delayed', 'wss-refusal', 'canned',
    'stop', 'stop-timeout', 'challenge'
];
const children = new Set();

async function bounded(promise, milliseconds, message) {
    let timer;
    try {
        return await Promise.race([promise, new Promise((resolve, reject) => {
            timer = setTimeout(() => reject(new Error(message)), milliseconds);
        })]);
    } finally {
        clearTimeout(timer);
    }
}

function require_file(file, mode, description) {
    try {
        fs.accessSync(file, mode);
    } catch (_) {
        throw new Error(description + ' missing: ' + file);
    }
}

function start(command, args, stdout) {
    const child = spawn(command, args, {stdio: ['ignore', stdout, 'inherit']});
    const state = {child, result: null};
    children.add(state);
    state.done = new Promise(resolve => {
        child.once('error', error => resolve({code: 1, error}));
        child.once('close', (code, signal) => resolve({code: code ?? 1, signal}));
    }).then(result => {
        state.result = result;
        return result;
    });
    return state;
}

async function stop(state) {
    if (!state) return;
    if (!state.result) {
        state.child.kill('SIGTERM');
        try {
            await bounded(state.done, 250, 'termination deadline');
        } catch (_) {
            state.child.kill('SIGKILL');
            await bounded(state.done, 1000, 'child did not stop');
        }
    }
    children.delete(state);
}

async function stop_all() {
    await Promise.all(Array.from(children, stop));
}

function ready(peer) {
    return new Promise((resolve, reject) => {
        let text = '';
        let received = false;
        peer.child.stdout.setEncoding('utf8');
        peer.child.stdout.on('data', chunk => {
            if (received) return;
            text += chunk;
            if (text.length > 128) {
                received = true;
                reject(new Error('peer ready line is too long'));
            } else if (text.includes('\n')) {
                received = true;
                const line = text.slice(0, text.indexOf('\n')).replace(/\r$/, '');
                if (!/^[1-9][0-9]*$/.test(line) || Number(line) > 65535)
                    reject(new Error('peer ready line has no valid port'));
                else resolve(line);
            }
        });
        peer.done.then(result => {
            if (!received) reject(new Error(result.error?.message || 'peer exited before its ready line'));
        });
    });
}

async function run_mode(options, emulator, mode) {
    console.log('real WebSocket: ' + mode);
    const peer_args = [mode];
    if (mode === 'canned') peer_args.push(options.replies);
    const peer = start(options.peer, peer_args, 'pipe');
    let wasm;
    try {
        const port = await bounded(ready(peer), 3000, 'peer ready deadline expired');
        wasm = start(emulator[0], [...emulator.slice(1), options.wasm, port, mode], 'inherit');
        const peer_failure = peer.done.then(result => {
            if (result.code !== 0)
                return Promise.reject(new Error(result.error?.message || 'peer failed with exit code ' + result.code));
            return new Promise(() => {});
        });
        const result = await bounded(Promise.race([wasm.done, peer_failure]),
            8000, 'wasm test deadline expired');
        if (result.error) return Promise.reject(result.error);
        if (result.code !== 0) return result.code;
        const peer_result = await bounded(peer.done, 3000, 'peer exit deadline expired');
        if (peer_result.code !== 0) return Promise.reject(new Error('peer failed with exit code ' + peer_result.code));
        return 0;
    } finally {
        await Promise.all([stop(wasm), stop(peer)]);
    }
}

async function main() {
    const args = process.argv.slice(2);
    const separator = args.indexOf('--');
    if (separator < 0 || separator % 2 !== 0)
        return Promise.reject(new Error('usage: run_websocket_test.cjs --peer file --wasm file [--mode mode] [--replies file] -- node [flags]'));
    const options = {replies: path.join(__dirname, 'line_websocket_replies.txt')};
    for (let i = 0; i < separator; i += 2) {
        const name = args[i].slice(2);
        if (!['peer', 'wasm', 'mode', 'replies'].includes(name) || !args[i].startsWith('--'))
            return Promise.reject(new Error('unknown launcher argument'));
        options[name] = args[i + 1];
    }
    const emulator = args.slice(separator + 1);
    if (!options.peer || !options.wasm || !emulator.length)
        return Promise.reject(new Error('the peer, wasm output and emulator are required'));
    require_file(options.peer, fs.constants.X_OK, 'the test peer');
    // The wasm output comes from another build, so its absence is a skip.
    for (const file of [options.wasm, options.wasm.replace(/\.js$/, '.wasm')]) {
        if (!fs.existsSync(file)) {
            console.error('skipped: the wasm test output is missing: ' + file);
            return 77;
        }
        require_file(file, fs.constants.R_OK, 'the wasm test output');
    }
    require_file(emulator[0], fs.constants.X_OK, 'the test emulator');
    const probe = spawnSync(emulator[0], [...emulator.slice(1), '-e',
        "process.exit(typeof WebAssembly.Suspending === 'function' && typeof WebSocket === 'function' ? 0 : 1)"],
    {timeout: 3000, stdio: 'pipe'});
    if (probe.error || probe.status !== 0)
        return Promise.reject(new Error('the emulator needs JSPI and the browser-style WebSocket API'));
    const selected = options.mode ? [options.mode] : modes;
    if (selected.some(mode => !modes.includes(mode))) return Promise.reject(new Error('unknown peer mode'));
    if (selected.includes('canned')) fs.accessSync(options.replies, fs.constants.R_OK);
    for (const mode of selected) {
        const result = await run_mode(options, emulator, mode);
        if (result !== 0) return result;
    }
    return 0;
}

let interrupted = false;
async function interrupt(code, error) {
    if (interrupted) return;
    interrupted = true;
    if (error) console.error(error.message || String(error));
    try {
        await stop_all();
    } finally {
        process.exit(code);
    }
}
process.on('SIGINT', () => { void interrupt(130); });
process.on('SIGTERM', () => { void interrupt(143); });
process.on('uncaughtException', error => { void interrupt(1, error); });
process.on('unhandledRejection', error => { void interrupt(1, error); });
const total_timer = setTimeout(() => { void interrupt(124, new Error('launcher deadline expired')); }, 90000);
main().then(async code => {
    clearTimeout(total_timer);
    await stop_all();
    process.exitCode = code;
}).catch(async error => {
    clearTimeout(total_timer);
    console.error(error.message);
    await stop_all();
    process.exitCode = 1;
});
