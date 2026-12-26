"use strict";
importScripts("analyzer.js");
const protocol = 1;
const ready = createAnalyzer();
ready.then(() => postMessage({ version: protocol, type: "ready", codecs: 4 }))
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
    send(id,5,bytes,offset);
}
let running = false;
let pending = null;

async function drain(module) {
    if (running) return;
    running = true;
    try {
        while (pending) {
            const job = pending;
            pending = null;
            module.cancelled = false;
            module.file = job.file;
            module.copied = 0;
            nextPacket = -1;
            page(module.file,job.id,0);
            const status = await module.ccall("openLocal", "number", ["number","number","number"],
                [job.file.size, job.format, job.detail || 0], {async:true});
            if (generation !== job.id || module.cancelled) continue;
            if (status < 0) throw new Error("Worker rejected input");
            if (job.measure)
                postMessage({type:"metrics", version:protocol, id:job.id, heap:module.HEAPU8.byteLength,
                             stack:module._sampledStack(), copied:module.copied});
            nextPacket = 0;
            advance(module,job.id);
        }
    } catch (error) {
        postMessage({type:"error",version:protocol,id:generation});
    } finally {
        running=false;
        if(!generation){
            module._closeLocal();
            module.file=null;
        }
    }
}

onmessage = async ({ data }) => {
    if (data.version !== protocol || typeof data.id !== "string" || data.id.length > 20)
        return;
    const module = await ready;
    const reply = message => postMessage({ ...message, version: protocol, id: data.id });
    if (data.type === "cancel" && generation === data.id) {
        generation="";
        pending=null;
        module.cancelled=true;
        reply({type:"cancelled"});
        if(!running){
            module.file=null;
            module._closeLocal();
        }
        return;
    }
    if (data.type === "credit" && !running) advance(module,data.id);
    if (data.type === "page" && module.file && !pending) {
        try { page(module.file,data.id,data.offset); }
        catch (error) { reply({type:"error"}); }
    }
    if (data.type === "open") {
        if (!(data.file instanceof File) || !Number.isSafeInteger(data.file.size) ||
            typeof FileReaderSync !== "function" || !data.id) {
            reply({type:"error"});
            return;
        }
        generation=data.id;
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
