"use strict";
importScripts("analyzer.js");
const protocol = 2;
const ready = createAnalyzer();
ready.then(module => postMessage({ version: protocol, type: "ready", codecs: module._capabilities() }))
    .catch(() => postMessage({ version: protocol, type: "error" }));

let generation = "";
let nextPacket = 0;
function send(id, kind, bytes, offset = 0) {
    if (bytes.length > 65536 || generation !== id) return;
    postMessage({version:protocol,type:"batch",id,kind,bytes,offset}, [bytes.buffer]);
}
function advance(module, id) {
    if (generation !== id || nextPacket < 0) return;
    const kind = module._packet(nextPacket++);
    if (kind === 4) nextPacket = -1;
    const ptr = module._address();
    send(id, kind, module.HEAPU8.slice(ptr,ptr+module._packetSize()));
}
function page(file, id, offset) {
    if (id !== generation || !Number.isSafeInteger(offset) || offset < 0 || offset > file.size) return;
    const bytes = new Uint8Array(new FileReaderSync().readAsArrayBuffer(file.slice(offset,offset+65536)));
    if (bytes.length !== Math.min(file.size-offset, 65536)) throw new Error("Short read");
    send(id,5,bytes,offset);
}
let png = null;
function pngPart(module, id, request) {
    if (!png || generation !== id || png.request !== request || !png.left) return;
    const count = Math.min(65536, png.left);
    const bytes = module.HEAPU8.slice(png.ptr, png.ptr + count);
    png.ptr += count;
    png.left -= count;
    postMessage({type:"batch", version:protocol, pngVersion:1, id, request, kind:png.left ? 6 : 7, bytes}, [bytes.buffer]);
}
let running = false;
let pending = null;

function release(module) {
    generation = "";
    png = null;
    pending = null;
    nextPacket = -1;
    module.cancelled = true;
    if (!running) {
        module.file = null;
        module._closeLocal();
    }
}

function sessionError(module, id, reason) {
    if (generation !== id) return;
    release(module);
    postMessage({type:"sessionError", version:protocol, id, reason});
}

async function drain(module) {
    if (running) return;
    running = true;
    try {
        while (pending) {
            const job = pending;
            pending = null;
            module.cancelled = false;
            if (job.type === "png") {
                const ptr = module._malloc(job.bytes.length);
                try {
                    module.HEAPU8.set(job.bytes,ptr);
                    const left = await module.ccall("pngQuery","number",["number","number"],
                                                    [ptr,job.bytes.length],{async:true});
                    if (generation !== job.id || module.cancelled) continue;
                    if (!left || left > 3*1024*1024) throw new Error("Invalid PNG reply");
                    png = {request:job.request, ptr:module._address(), left};
                    pngPart(module,job.id,job.request);
                } catch (error) {
                    sessionError(module,job.id,"png");
                } finally {
                    module._free(ptr);
                }
                continue;
            }
            module.file = job.file;
            module.copied = 0;
            module.readFailed = false;
            nextPacket = -1;
            try {
                page(module.file, job.id, 0);
                const args = job.options || [0,0,3,0,2,-1,-1];
                if (!Array.isArray(args) || args.length !== 7 || !args.every(Number.isSafeInteger)) {
                    sessionError(module, job.id, "options");
                    continue;
                }
                module._options(...args);
                const status = await module.ccall("openLocal", "number", ["number","number","number"],
                    [job.file.size, job.format, job.detail || 0], {async:true});
                if (generation !== job.id || module.cancelled) continue;
                // An optional child trace can fail after a complete archive
                // selection. Publish its diagnostic and keep the File for retry.
                if (status < 0 || (module.readFailed && !module._retryableChildRead())) {
                    sessionError(module, job.id, module.readFailed ? "read" : "size");
                    continue;
                }
                if (job.measure)
                    postMessage({type:"metrics", version:protocol, id:job.id, heap:module.HEAPU8.byteLength,
                                 stack:module._sampledStack(), copied:module.copied});
                nextPacket = 0;
                advance(module, job.id);
            } catch (error) {
                sessionError(module, job.id, "read");
            }
        }
    } finally {
        running = false;
        if (!generation) release(module);
    }
}

onmessage = async ({ data }) => {
    if (data.version !== protocol || typeof data.id !== "string" || data.id.length > 20)
        return;
    const module = await ready;
    const reply = message => postMessage({ ...message, version: protocol, id: data.id });
    if (data.type === "cancel" && generation === data.id) {
        release(module);
        reply({type:"cancelled"});
        return;
    }
    if (data.type === "credit" && !running) advance(module,data.id);
    // PNG queries never replace the File. Keep serving its pages while a
    // superseded query yields so ByteRows can release its request slots.
    if (data.type === "page" && module.file && (!pending || pending.type === "png")) {
        try { page(module.file,data.id,data.offset); }
        catch (error) { sessionError(module, data.id, "read"); }
    }
    if (generation && data.id === generation && data.pngVersion === 1 && typeof data.request === "string") {
        if (data.type === "pngCredit") pngPart(module,data.id,data.request);
        if (data.type === "png" && data.bytes instanceof Uint8Array && data.bytes.length<=128 && nextPacket<0) {
            png = null;
            module.cancelled=true;
            pending=data;
            await drain(module);
        }
    }
    if (data.type === "open") {
        png = null;
        if (!data.id) return;
        generation = data.id;
        if (!(data.file instanceof File) || typeof FileReaderSync !== "function") {
            sessionError(module, data.id, "read");
            return;
        }
        if (!Number.isSafeInteger(data.file.size) || data.file.size < 0) {
            sessionError(module, data.id, "size");
            return;
        }
        module.cancelled=true;
        pending=data;
        await drain(module);
    }
    if (!running && data.type === "fixture" && data.bytes instanceof Uint8Array && data.bytes.length <= 65536) {
        running=true;
        const ptr = module._malloc(Math.max(1, data.bytes.length));
        try {
            module.cancelled=false;
            module.HEAPU8.set(data.bytes, ptr);
            const status=await module.ccall("fixture","number",["number","number","number"],
                [ptr,data.bytes.length,data.format],{async:true});
            reply({ type:"result", status, delivered:module._delivered(), verified:module._verified() });
        } finally {
            module._free(ptr);
            running=false;
            if(pending)await drain(module);
        }
    }
};
