// To view the license please visit
// https://github.com/IDNI/parser/blob/main/LICENSE.md

(() => {
    const test = Module['line_ws_test'] = {
        mode: 0, sockets: [], states: [], buffers: [], late: [], ticks: 0,
        sent: null, grew: false
    };
    class websocket_double {
        constructor(url) {
            if (test.mode === 1) throw new Error('hidden constructor detail');
            this.mode = test.mode;
            this.url = url;
            this.readyState = 0;
            this.bufferedAmount = 0;
            this.binaryType = 'blob';
            this.listeners = {};
            this.close_calls = 0;
            test.sockets.push(this);
            queueMicrotask(() => {
                if (this.readyState !== 0 || this.mode === 2) return;
                if (this.mode === 3 || this.mode === 4) {
                    this.readyState = 3;
                    this.emit(this.mode === 3 ? 'error' : 'close');
                    return;
                }
                this.readyState = 1;
                this.emit('open');
                if (this.mode === 10)
                    this.emit('message', {data: '{"challenge":"' + 'c'.repeat(64) + '"}'});
                if (this.mode === 5) {
                    this.emit('message', {data: 'first'});
                    this.emit('message', {data: 'second'});
                    this.readyState = 3;
                    this.emit('close');
                }
            });
        }
        addEventListener(name, listener) {
            if (!this.listeners[name]) this.listeners[name] = new Set();
            this.listeners[name].add(listener);
        }
        removeEventListener(name, listener) {
            if (this.listeners[name]) this.listeners[name].delete(listener);
        }
        emit(name, event = {}) {
            for (const listener of Array.from(this.listeners[name] || [])) listener(event);
        }
        send(text) {
            if (this.mode === 6 || this.readyState !== 1)
                throw new Error('hidden send detail');
            test.sent = text;
            if (this.mode === 10) {
                // The made-up proof of the client is "p:" and the nonce.
                const right = text === '{"cmd":"new","proof":"p:' + 'c'.repeat(64) + '"}';
                this.emit('message', {data: right ? '{"status":"ok"}' : '{"status":"error"}'});
                return;
            }
            if (this.mode === 7 || this.mode === 8) {
                this.bufferedAmount = 8;
                setTimeout(() => { test.ticks++; }, 0);
                if (this.mode === 7) setTimeout(() => { this.bufferedAmount = 0; }, 20);
                return;
            }
            this.emit('message', {data: text});
        }
        close(code) {
            this.close_calls++;
            this.close_code = code;
            if (this.readyState === 3) return;
            this.readyState = 2;
            if (this.mode === 9) return;
            queueMicrotask(() => {
                this.readyState = 3;
                this.emit('close');
            });
        }
    }
    globalThis.WebSocket = websocket_double;
})();
