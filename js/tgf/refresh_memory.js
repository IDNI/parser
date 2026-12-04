// In Chrome before 150.0.7871.46, a worker that loads while another thread
// grows the memory keeps an old buffer. grow(0) gives it the new one.
if (typeof WorkerGlobalScope !== 'undefined' && self instanceof WorkerGlobalScope)
	self.addEventListener('message', e => e.data?.wasmMemory?.grow(0));
