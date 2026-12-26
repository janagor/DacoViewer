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
onmessage = async ({ data }) => {
    if (data.version !== protocol || typeof data.id !== "string")
        return;
    const module = await ready;
    const reply = message => postMessage({ ...message, version: protocol, id: data.id });
    if (data.type === "cancel") { generation=""; module.file = null; module._closeLocal(); return; }
    if (data.type === "credit") advance(module,data.id);
    if (data.type === "page" && module.file) page(module.file,data.id,data.offset);
    if (data.type === "open") {
        if (!(data.file instanceof File) || !Number.isSafeInteger(data.file.size) || typeof FileReaderSync !== "function") {
            reply({type:"error"}); return;
        }
        generation=data.id;
        module.file=data.file;
        page(module.file,generation,0);
        const status = module._openLocal(data.file.size, data.format, data.detail || 0);
        if (status < 0) { reply({type:"error"});return; }
        nextPacket=0;
        advance(module,generation);
    }
    if (data.type === "fixture" && data.bytes instanceof Uint8Array && data.bytes.length <= 65536) {
        const ptr = module._malloc(Math.max(1, data.bytes.length));
        try {
            module.HEAPU8.set(data.bytes, ptr);
            const status = module._fixture(ptr, data.bytes.length, data.format);
            reply({ type: "result", status, delivered: module._delivered(), verified: module._verified() });
        } finally {
            module._free(ptr);
        }
    }
};
