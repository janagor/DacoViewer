"use strict";
importScripts("analyzer.js");
const protocol = 1;
const ready = createAnalyzer();
ready.then(() => postMessage({ version: protocol, type: "ready", codecs: 4 }))
    .catch(() => postMessage({ version: protocol, type: "error" }));

onmessage = async ({ data }) => {
    if (data.version !== protocol || typeof data.id !== "string")
        return;
    const module = await ready;
    const reply = message => postMessage({ ...message, version: protocol, id: data.id });
    if (data.type === "cancel") { module.file = null; module._closeLocal(); return; }
    if (data.type === "open") {
        if (!(data.file instanceof File) || !Number.isSafeInteger(data.file.size) || typeof FileReaderSync !== "function") {
            reply({type:"error"}); return;
        }
        module.file = data.file;
        const status = module._openLocal(data.file.size, data.format, data.detail || 0);
        reply({type:"result", status, delivered:module._delivered(),verified:module._verified()});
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
