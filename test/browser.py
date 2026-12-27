"""Serve a local build and verify picker-to-worker snapshots with network access blocked."""
from base64 import b64encode
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import struct
import sys
import threading
import time
import zlib

from playwright.sync_api import sync_playwright


# Inject failures only in the worker created by the fault test page. Register
# the listener before importing the production worker so it sees each open.
fault_worker = """
const Reader = self.FileReaderSync;
let failAt = 0, calls = 0, fault, childFailed = false;
addEventListener("message", ({data}) => {
    if (data.type === "open") {
        fault = data.file.name;
        calls = 0;
        failAt = fault === "first" ? 1 : fault === "later" ? 2 : 0;
        if (fault === "child") {
            // Fail exactly the nested DEFLATE slice once across generations.
            const file = data.file, slice = file.slice.bind(file);
            file.slice = (start, end) => {
                if (!childFailed && start === 73 && end === 79) {
                    childFailed = true;
                    failAt = calls + 1;
                }
                return slice(start, end);
            };
        }
        if (fault === "sparse") {
            // Insert a virtual hole after the BigTIFF header. Keep the real
            // worker reader, Blob slicing, protocol and Qt picker in the test.
            const file = data.file, gap = 2 ** 32, slice = file.slice.bind(file);
            Object.defineProperty(file, "size", {value:gap + file.size});
            file.slice = (start, end) => {
                end = Math.min(file.size, end);
                if (end - start > 65536) throw new RangeError();
                const parts = [];
                if (start < 16) parts.push(slice(start, Math.min(end, 16)));
                const zeros = Math.min(end, gap + 16) - Math.max(start, 16);
                if (zeros > 0) parts.push(new Uint8Array(zeros));
                if (end > gap + 16) parts.push(slice(Math.max(16, start - gap), end - gap));
                return new Blob(parts);
            };
        }
        if (fault === "size")
            Object.defineProperty(data.file, "size", {value:2**53});
    }
    if (data.type === "page" && fault === "page") failAt = calls + 1;
});
self.FileReaderSync = class {
    readAsArrayBuffer(blob) {
        if (++calls === failAt) throw new DOMException("Test read failure");
        return new Reader().readAsArrayBuffer(blob);
    }
};
importScripts("analysis-worker.js");
"""


class QuietHandler(SimpleHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/fault-worker.js":
            return super().do_GET()
        self.send_response(200)
        self.send_header("Content-Type", "application/javascript")
        self.end_headers()
        self.wfile.write(fault_worker.encode())


    def log_message(self, *_):
        pass


# Public known answers from snapshot.cpp. Force raw DEFLATE at the protocol
# boundary because the stream lacks a signature. Other inputs use detection.
corpus = [
    ("44524c3100000000010400000002000000f1080d9b8141ff000000000000000000000000", 2, 168, 184),
    ("72040c0800", 4, 21, 33),
    ("789c72040c0800028e0105", 3, 37, 49),
    ("1f8b08000000000002ff72040c0800f1080d9b04000000", 5, 101, 113),
]

monitor = """
window.addEventListener("load", () => {
    const load = window.qtLoad;
    window.qtLoad = async options => {
        const module = await load(options);
        window.bridge = module.viewer;
        return module;
    };
});
window.ready = false;
window.errors = [];
window.sessionErrors = [];
window.Worker = class extends Worker {
    postMessage(data, ...args) {
        if (this === window.viewerWorker && data.type === "open" && window.report)
            report.expected = data.id;
        // Hover replies contain the same coordinate but omit the trace.
        // Query v3 carries Locate just after the four pixel fields.
        if (this === window.viewerWorker && data.type === "png" && data.pngVersion === 3
            && data.bytes[40] !== 8)
            report.pngRequest = data.request;
        super.postMessage(data, ...args);
    }
    constructor(...args) {
        if (location.search === "?faults") args[0] = "fault-worker.js";
        super(...args);
        window.viewerWorker ??= this;
        this.addEventListener("message", ({data}) => {
            if (data.type === "ready") window.ready = data.version === 2 && data.codecs === 21;
            if (data.type === "error") errors.push("worker");
            if (data.type === "sessionError") sessionErrors.push(data.reason);
            if (data.type === "metrics") report.metrics = data;
            if (data.type === "cancelled") report.delay = performance.now() - report.cancel;
            if (data.type !== "batch") return;
            if (this === window.viewerWorker && data.id !== report.expected) return;
            if (data.kind === 7 && data.pngVersion === 3 && data.request === report.pngRequest
                && data.bytes.length > 800 && data.bytes.length < 8192) {
                report.png = Array.from(data.bytes);
            }
            if (this === window.probe && data.kind === 5 && data.id === "solid") {
                setTimeout(() => {
                    report.cancel = performance.now();
                    this.postMessage({type:"cancel", version:2, id:data.id});
                }, 12);
            }
            if (data.kind === 5 && data.id === "999") {
                report.cancel = performance.now();
                this.postMessage({type:"cancel", version:2, id:data.id});
            }
            if (data.bytes.length > 65536) errors.push("oversize");
            if (data.kind === 5 && !report.first) report.first = performance.now() - report.started;
            if (data.kind === 4) report.done = true;
            if (data.kind < 4) {
                if (data.kind !== 3 || data.bytes.length < 65536)
                    report.parts.push([data.kind, Array.from(data.bytes)]);
                if (this === window.probe)
                    this.postMessage({type:"credit", version:2, id:data.id});
            }
        });
    }
};
window.resetReport = () => {
    window.report = {started:performance.now(), parts:[], done:false};
};
window.openProbe = ([bytes, format, id, options]) => {
    window.resetReport();
    probe.postMessage({type:"open", version:2, id, format, options, measure:true,
                       file:new File([new Uint8Array(bytes)], "sample")});
};
"""


def wire_stats(header):
    offset = 148
    for _ in range(3):
        size, = struct.unpack_from("<I", header, offset)
        offset += 4 + size
    return struct.unpack_from("<QQQQ", header, offset + 8)


def packet_spans(parts):
    for kind, data in parts:
        if kind != 2:
            continue
        chunk = bytes(data)
        pos = 0
        while pos < len(chunk):
            start, end = struct.unpack_from("<QQ", chunk, pos + 20)
            mapping, = struct.unpack_from("<I", chunk, pos + 64)
            if mapping == 2:
                yield start, end
            pos += 141
            for _ in range(3):
                size, = struct.unpack_from("<I", chunk, pos)
                pos += 4 + size
        assert pos == len(chunk)


def pick(page, name="sample.drl", data=None):
    page.evaluate("resetReport()")
    with page.expect_file_chooser(timeout=5000) as pending:
        page.mouse.move(150, 90)
        page.mouse.click(204, 30, delay=70)
    pending.value.set_files({"name": name, "mimeType": "application/octet-stream",
                             "buffer": data or bytes.fromhex(corpus[0][0])})
    page.wait_for_function("report.first !== undefined || sessionErrors.length || errors.length",
                           timeout=5000)


def check_selection(page, selected):
    # Inspect the actual Qt rendering. Green cell backgrounds must occupy
    # bytes 21 and 22 on the wire and all four decoded bytes.
    for _ in range(12):
        page.wait_for_timeout(125)
        png = b64encode(page.screenshot()).decode()
        matches = page.evaluate("""async png => {
            const bytes = Uint8Array.from(atob(png), c => c.charCodeAt(0));
            const bitmap = await createImageBitmap(new Blob([bytes], {type:"image/png"}));
            const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
            const ctx = canvas.getContext("2d");
            ctx.drawImage(bitmap, 0, 0);
            bitmap.close();
            function highlighted(x,y) {
                const px = ctx.getImageData(x,y,30,20).data;
                let count = 0;
                for(let i=0; i<px.length; i+=4)
                    if(px[i]===32 && px[i+1]===88 && px[i+2]===79) count++;
                return count>300;
            }
            return [highlighted(676,217),highlighted(714,217),
                    ...[486,524,562,600].map(x=>highlighted(x,644))];
        }""", png)
        if matches == [selected] * 6:
            return
    raise AssertionError(("Qt packet highlights", matches, selected))


def await_preview(page, name):
    # Check the rendered thumbnail itself, independent of the worker snapshot.
    for _ in range(10):
        png = b64encode(page.screenshot()).decode()
        colors = page.evaluate("""async ([png, x]) => {
            const bytes = Uint8Array.from(atob(png), c => c.charCodeAt(0));
            const bitmap = await createImageBitmap(new Blob([bytes], {type:"image/png"}));
            const ctx = new OffscreenCanvas(bitmap.width, bitmap.height).getContext("2d");
            ctx.drawImage(bitmap, 0, 0);
            bitmap.close();
            const p = ctx.getImageData(x, 150, 370, 280).data;
            let red = 0, green = 0, wave = 0;
            for (let i=0; i<p.length; i+=4) {
                if (p[i]===255 && !p[i+1] && !p[i+2]) ++red;
                if (!p[i] && p[i+1]===255 && !p[i+2]) ++green;
                if (p[i]===105 && p[i+1]===215 && p[i+2]===189) ++wave;
            }
            return [red,green,wave];
        }""", [png, page.viewport_size["width"] * 3 // 4 - 185 if name == "sample.qoi" else 710 if name == "split.png" else 25])
        if (colors[2] > 170 if name == "sample.flac" else min(colors[:2]) > 5000):
            return
        page.wait_for_timeout(100)
    raise AssertionError((name, colors))


def qoi_selection(page, corpus):
    pick(page, "mixed.qoi", (corpus / "mixed.qoi").read_bytes())
    page.wait_for_function("report.done && report.png")
    page.wait_for_timeout(450)

    def select(x, y, expected):
        page.mouse.click(x, y, delay=60)
        page.wait_for_function(f"report.png?.[24] === {expected}", timeout=5000)
        page.wait_for_timeout(200)
        return bytes(page.evaluate("report.png"))

    last = select(1335, 424, 6)
    assert struct.unpack_from("<5I", last, 24) == (6, 0, 0, 0, 10)
    assert struct.pack("<QQ", 23*8, 24*8) in last
    assert struct.pack("<IQ", 0x0a141e28, 0) in last
    page.mouse.click(975, 147, delay=60)  # Color cache
    page.wait_for_timeout(250)
    first = select(58, 824, 0)  # Follow source
    assert struct.pack("<QQ", 14*8, 19*8) in first
    select(1325, 824, 6)  # Return to the pin
    run = select(1140, 424, 4)
    assert struct.pack("<QQ", 22*8, 23*8) in run
    assert struct.pack("<QQQQ", 22, 23, 3, 6) in run
    for stage in (1, 2, 4, 0):
        page.mouse.click(143 + stage*275, 147, delay=50)
        page.wait_for_timeout(150)
    page.set_viewport_size({"width": 750, "height": 660})
    page.wait_for_timeout(350)
    page.mouse.click(520, 165, delay=50)
    page.wait_for_timeout(250)
    page.set_viewport_size({"width": 1400, "height": 920})
    page.wait_for_timeout(350)
    pick(page, "again.qoi", (corpus / "sample.qoi").read_bytes())
    page.wait_for_function("report.done && report.png")
    assert bytes(page.evaluate("report.png"))[24:32] == bytes(8)
    await_preview(page, "sample.qoi")
    print("QOI picker, INDEX source, return, shared RUN, stages and replacement passed")


def png_selection(page, corpus):
    # Compare actual worker semantics to the independent snapshot.cpp answer,
    # then check the rendered selection and scrub from file bits to the reconstructed pixel.
    pick(page, "worked.png", (corpus / "worked.png").read_bytes())
    page.wait_for_function("report.done && report.png")
    page.wait_for_timeout(350)
    page.mouse.click(1160, 500, delay=50)
    page.wait_for_function("report.png?.[24] === 1 && report.png?.[28] === 1")
    packet = bytes(page.evaluate("report.png"))
    assert struct.unpack_from("<5I", packet, 24) == (1, 1, 0, 0, 120)
    assert struct.unpack_from("<4Q", packet, 80) == (1, 7, 11, 9)
    assert struct.unpack_from("<7I", packet, 112) == (4, 110, 90, 88, 110, 10, 120)
    assert b"00111010" in packet
    assert struct.pack("<QQQQ", 1683, 1688, 1784, 1787) in packet

    def rendered():
        page.wait_for_timeout(400)
        png = b64encode(page.screenshot()).decode()
        return page.evaluate("""async png => {
            const bytes = Uint8Array.from(atob(png), c => c.charCodeAt(0));
            const bitmap = await createImageBitmap(new Blob([bytes], {type:"image/png"}));
            const ctx = new OffscreenCanvas(bitmap.width, bitmap.height).getContext("2d");
            ctx.drawImage(bitmap, 0, 0);
            const p = ctx.getImageData(0,0,bitmap.width,bitmap.height).data;
            const colors = [0xfa8e90, 0x8a8283, 0x20584f, 0x6595c9, 0x76e5c4, 0xdcb4ff];
            let outline=0, counts=colors.map(() => 0), heat=0, extracted=0;
            for(let i=0;i<p.length;i+=4) {
                const x=(i/4)%bitmap.width, y=Math.floor((i/4)/bitmap.width);
                if (y<165 || y>725) continue;
                const rgb=(p[i]<<16) + (p[i+1]<<8) + p[i+2];
                if (x>705 && rgb===0x76ffe2) ++outline;
                if (x<700) {
                    const k=colors.indexOf(rgb);
                    if (k>=0) ++counts[k];
                    if (rgb === 0x000c00) ++extracted;
                    if (p[i]>200 && p[i+1]>120 && p[i+2]===38) ++heat;
                }
            }
            bitmap.close();
            counts.push(heat, extracted);
            return [outline,counts];
        }""", png)

    def tree_colors():
        # Count actual strokes on the tree canvas, excluding the controls.
        page.wait_for_timeout(250)
        png = b64encode(page.screenshot()).decode()
        return page.evaluate("""async png => {
            const bytes = Uint8Array.from(atob(png), c => c.charCodeAt(0));
            const bitmap = await createImageBitmap(new Blob([bytes], {type:"image/png"}));
            const ctx = new OffscreenCanvas(bitmap.width, bitmap.height).getContext("2d");
            ctx.drawImage(bitmap, 0, 0);
            bitmap.close();
            if (ctx.canvas.width === 750) {
                // Check the path, eight filled bit buttons and the bottom
                // playback row with Technical details open.
                function count(x, y, w, h, color) {
                    const pixels = ctx.getImageData(x, y, w, h).data;
                    let hits = 0;
                    for (let i=0; i<pixels.length; i+=4) {
                        const rgb = (pixels[i]<<16) + (pixels[i+1]<<8) + pixels[i+2];
                        if (rgb === color) ++hits;
                    }
                    return hits;
                }
                return [count(60, 305, 300, 130, 0x76e5c4),
                        count(60, 410, 210, 95, 0x20584f),
                        count(12, ctx.canvas.height-50, 150, 45, 0x23354c)];
            }
            const p = ctx.getImageData(55, 330, 635, 337).data;
            let mint=0, amber=0;
            for (let i=0; i<p.length; i+=4) {
                if (p[i]===118 && p[i+1]===229 && p[i+2]===196) ++mint;
                if (p[i]===255 && p[i+1]===188 && p[i+2]===102) ++amber;
            }
            return [mint,amber];
        }""", png)

    # Check rendered channel bars, heatmap, selected byte, history, code
    # path and structural bits. The right raster must stay mounted throughout.
    for step, minimum in enumerate((20, 800, 1000, 1000, 10000, 300)):
        stage = 5 - step
        if step:
            page.mouse.click(125 + step * 230, 148, delay=40)
        outline, counts = rendered()
        assert outline > 500 and counts[stage] > minimum, (stage, outline, counts)
        assert bool(counts[1]) == (stage == 1), (stage, counts)
        if stage == 0:
            page.mouse.click(331, 180, delay=40)  # Extract G
            assert rendered()[1][7] > 3000
            page.mouse.click(1160, 500, delay=40)  # Reset to the whole pixel
            assert rendered()[1][7] == 0
        if stage == 1:
            page.mouse.click(78, 716, delay=40)  # Individual R heatmap
            assert rendered()[1][6] > 10000
            page.mouse.click(34, 716, delay=40)
            assert rendered()[1][1] > 10000
        if stage == 4:
            initial, amber = tree_colors()
            assert initial > 500 and not amber, (initial, amber)
            page.mouse.click(32, 722)  # Root
            root, _ = tree_colors()
            assert root < initial, (root, initial)
            page.mouse.click(254, 722)  # Last bit
            assert tree_colors()[0] == initial
            page.mouse.click(453, 350)  # Inspect prefix 1
            assert tree_colors()[1] > 80
            page.mouse.wheel(0, -180)
            page.wait_for_timeout(200)
            page.keyboard.press("r")
            assert tree_colors() == [initial, 0]
            # Selecting a sibling byte must update the traced instruction.
            page.mouse.click(255, 195, delay=40)
            page.wait_for_function("report.png?.[32] === 1 && report.png?.[96] === 12")
            page.mouse.click(155, 195, delay=40)
            page.wait_for_function("report.png?.[32] === 0 && report.png?.[96] === 11")
            page.mouse.click(650, 234)  # Full view and back
            assert rendered()[0] == 0
            page.mouse.click(1350, 234)
            assert rendered()[0] > 500
            page.set_viewport_size({"width": 750, "height": 660})
            page.wait_for_timeout(350)
            page.mouse.click(82, 584, delay=50)  # Technical details
            for height in (660, 710, 730):
                page.set_viewport_size({"width": 750, "height": height})
                path, ribbon, timeline = tree_colors()
                assert path > 200 and ribbon > 2800 and timeline > 1200, (
                    height, path, ribbon, timeline)
            page.mouse.click(82, 558, delay=50)
            page.set_viewport_size({"width": 1400, "height": 920})
            page.wait_for_timeout(350)
            page.mouse.click(1160, 500, delay=50)  # Return to combined channels
            page.wait_for_timeout(250)
            page.mouse.click(595, 691)  # Leave during local playback
    page.mouse.click(125, 148, delay=40)
    outline, counts = rendered()
    assert outline > 500 and counts[5] > 20, (outline, counts)
    page.mouse.move(321, 868)
    page.mouse.down()
    page.mouse.move(1240, 868, steps=7)
    page.mouse.up()
    outline, counts = rendered()
    assert outline > 500 and counts[0] > 300, (outline, counts)
    # Cancel an in-flight PNG analysis, then select the same coordinate
    # from a different source generation through the real picker.
    pick(page, "trace.png", (corpus / "trace.png").read_bytes())
    page.mouse.click(1320, 30, delay=30)
    page.wait_for_function("!bridge.id && !bridge.file", timeout=6000)
    pick(page, "again.png", (corpus / "worked.png").read_bytes())
    page.wait_for_function("report.done && report.png")
    assert bytes(page.evaluate("report.png"))[24:32] == bytes(8)
    print("PNG picker, six linked views, exact fragments, scrub, cancellation and replacement passed")


def replay_bounds(page):
    # A 17 MiB file is pageable beyond the 16 MiB analysis limit. Replaying a
    # padded decimal within the cap replaces the session, while an offset at
    # the cap must leave the inspection intact.
    page.evaluate("resetReport()")
    with page.expect_file_chooser(timeout=5000) as pending:
        page.mouse.click(204, 30, delay=70)
    pending.value.element.evaluate("""element => {
        const transfer = new DataTransfer();
        transfer.items.add(new File([new Uint8Array(17 << 20)], "large"));
        element.files = transfer.files;
        element.dispatchEvent(new Event('change', {bubbles:true}));
    }""")
    page.wait_for_function("report.done")
    page.wait_for_timeout(300)

    def replay(offset):
        page.mouse.click(1040, 130)
        page.keyboard.press("Control+a")
        page.keyboard.type(offset)
        page.evaluate("resetReport()")
        page.mouse.click(1220, 130, delay=70)

    previous = page.evaluate("bridge.id")
    replay("08")
    page.wait_for_function("report.done", timeout=5000)
    current = page.evaluate("bridge.id")
    assert current != previous
    page.wait_for_timeout(300)
    replay("16777216")
    page.wait_for_timeout(500)
    assert page.evaluate("bridge.id") == current


def faults(browser, url):
    page = browser.new_page(viewport={"width": 1400, "height": 920})
    page.add_init_script(monitor)
    page.goto(url + "?faults")
    page.wait_for_function("window.ready")
    page.wait_for_timeout(500)
    page.context.set_offline(True)
    for name in ("first", "later", "page", "size"):
        pick(page, name)
        page.wait_for_function("sessionErrors.length", timeout=5000)
        assert page.evaluate("sessionErrors.shift()") == ("size" if name == "size" else "read")
        page.wait_for_function("!bridge.file && !bridge.id && !bridge.queue.length")
        assert page.evaluate("bridge.state") == 1
        page.wait_for_timeout(200)
        pick(page)
        page.wait_for_function("report.done", timeout=5000)
        page.wait_for_timeout(250)
    page.evaluate("""viewerWorker.dispatchEvent(new MessageEvent('message',
        {data:{version:2,id:'1',type:'sessionError',reason:'read'}}))""")
    page.wait_for_timeout(200)
    page.mouse.click(503, 653)
    check_selection(page, True)
    assert page.evaluate("sessionErrors.shift()") == "read"  # Stale id injected above.
    pick(page, "child", (Path(__file__).parent / "corpus" / "wide.zip").read_bytes())
    page.wait_for_function("report.done", timeout=5000)
    page.wait_for_timeout(400)
    page.mouse.click(104, 210)
    for status in (8, 0):
        page.wait_for_timeout(400)
        page.evaluate("resetReport()")
        page.mouse.click(105, 772)
        page.wait_for_function("report.done || sessionErrors.length", timeout=5000)
        assert page.evaluate("!!bridge.file && !!bridge.id && !sessionErrors.length")
        parts = page.evaluate("report.parts")
        header = bytes(parts[0][1])
        assert struct.unpack_from("<II", header, 8) == (6, status)
        assert struct.unpack_from("<QQ", header, 80) == (4, 4)
        assert struct.unpack_from("<I", header, 128) == (2,)
        assert [bytes(buf) for k, buf in parts if k == 3] == [b"ABCD"]
        records = b"".join(bytes(buf) for k, buf in parts if k == 2)
        assert b"1  same" in records and b"2  same" in records
        assert bool(list(packet_spans(parts))) == (status == 0)
    page.wait_for_timeout(400)
    wide = bytearray((Path(__file__).parent / "corpus" / "wide.tif").read_bytes())
    for pos in (8, 164, 324, 344):
        wide[pos+3] = 1
    pick(page, "sparse", bytes(wide))
    page.wait_for_function("report.done", timeout=15000)
    report = page.evaluate("report")
    header = bytes(report["parts"][0][1])
    assert struct.unpack_from("<QII", header) == (2**32 + len(wide), 13, 0)
    assert [bytes(buf) for k, buf in report["parts"] if k == 3] == [bytes.fromhex("ff0000") * 2]
    page.close()

    failed = browser.new_page(viewport={"width": 1400, "height": 920})
    failed.add_init_script(monitor)
    failed.route("**/analysis-worker.js", lambda route: route.fulfill(
        content_type="application/javascript", body='postMessage({version:2,type:"error"})'))
    failed.goto(url)
    failed.wait_for_function("errors.length > 0", timeout=10000)
    failed.wait_for_timeout(500)
    choosers = []
    failed.on("filechooser", lambda _: choosers.append(True))
    failed.mouse.click(204, 30)
    failed.wait_for_timeout(250)
    assert not choosers and failed.evaluate("bridge.state") == -1
    failed.close()


def run(engine, url):
    browser = engine.launch()
    page = browser.new_page(viewport={"width": 1400, "height": 920})
    page.add_init_script(monitor)
    categories = []
    failures = []
    page.on("pageerror", lambda _: failures.append("page"))
    start = time.monotonic()
    page.goto(url)
    page.wait_for_function("window.ready")
    startup = (time.monotonic() - start) * 1000
    page.wait_for_timeout(500)

    # Keep one worker for all automated cases, including recovery. The UI
    # drives a separate worker through the actual picker and Qt event loop.
    page.evaluate("window.ready = false; window.probe = new Worker('analysis-worker.js'); true")
    page.wait_for_function("window.ready")

    def deny(route):
        categories.append(route.request.resource_type)
        route.abort()

    page.context.route("**/*", deny)
    page.context.set_offline(True)

    def result():
        page.wait_for_function("window.report?.done", timeout=15000)
        report = page.evaluate("window.report")
        header = bytes(report["parts"][0][1])
        fmt, status = struct.unpack_from("<II", header, 8)
        delivered, verified = struct.unpack_from("<QQ", header, 80)
        return report, fmt, status, delivered, verified

    def choose_format(index):
        page.mouse.click(419, 30, delay=60)
        page.wait_for_timeout(200)
        page.keyboard.press("Home", delay=20)
        for _ in range(index):
            page.keyboard.press("ArrowDown", delay=20)
        page.keyboard.press("Enter", delay=20)
        page.wait_for_timeout(300)

    corpus_root = Path(__file__).parent / "corpus"
    choose_format(16)
    pick(page, "raw1", (corpus_root / "raw1").read_bytes())
    assert result()[1:3] == (16, 7)
    page.wait_for_timeout(300)
    page.mouse.click(238, 103)
    page.keyboard.press("Control+a")
    page.keyboard.type("4096")
    page.keyboard.press("Tab")
    page.evaluate("resetReport()")
    page.mouse.click(1090, 103)
    report, *values = result()
    assert values == [16, 0, 4, 0], values
    assert [bytes(buf) for k, buf in report["parts"] if k == 3] == [b"ABCD"]
    # The worker delivers completion before Qt processes it and updates the
    # format selector. Allow the same settling time as after other opens.
    page.wait_for_timeout(300)
    for index, name in ((17, "raw2"), (15, "sample.lzma"), (19, "sample.br"),
                        (8, "wrapped.tgz"), (9, "wrapped.tbz")):
        choose_format(index)
        pick(page, name, (corpus_root / name).read_bytes())
        assert result()[1:3] == (index, 1 if index in (8, 9) else 0), name
        page.wait_for_timeout(150)
    choose_format(0)
    pick(page)
    drl = result()[1:]
    assert drl == (2, 0, 4, 4), drl
    page.wait_for_timeout(350)
    page.mouse.click(503, 653)
    check_selection(page, True)
    page.mouse.click(500, 169)
    check_selection(page, False)
    page.mouse.click(520, 880)
    check_selection(page, True)
    replay_bounds(page)
    page.keyboard.press("Tab")
    png_selection(page, corpus_root)
    qoi_selection(page, corpus_root)
    page.set_viewport_size({"width": 1200, "height": 800})
    generation = 0

    def inspect(data, raw=False):
        nonlocal generation
        generation += 1
        page.evaluate("openProbe", [list(data), 4 if raw else 0, str(generation)])
        return result()

    for wire, expected, begin, end in corpus:
        data = bytes.fromhex(wire)
        raw = expected == 4
        assert inspect(data[:-1], raw)[2] != 0
        if not raw:
            bad = bytearray(data)
            bad[{2: 17, 3: -1, 5: -8}[expected]] ^= 1
            assert inspect(bytes(bad))[2] != 0
        report, fmt, status, delivered, verified = inspect(data, raw)
        assert (fmt, status, delivered, verified) == (expected, 0, 4, 0 if raw else 4)
        assert (begin, end) in set(packet_spans(report["parts"]))
        assert [bytes(chunk) for kind, chunk in report["parts"] if kind == 3] == [b"AAAA"]
    samples = [
        ("frames.zst", 14, 2, b"ABCD"), ("streams.xz", 18, 2, b"ABCD"),
        ("stereo.flac", 20, 0, bytes.fromhex("00800000ff7f0100")),
        ("dispose.gif", 12, 3, bytes.fromhex("ff0000ff") * 2),
        ("copy.7z", 21, 1, b"ABCD"), ("override.tar", 7, 1, b"ABCD"),
        ("tiles.tif", 13, 1, bytes.fromhex("ff0000") * 34),
        ("palette.png", 11, 0, bytes([64])),
        ("key.png", 11, 0, bytes.fromhex("123456789abcffffffffffff")),
        ("gray.png", 11, 0, bytes.fromhex("1234ffff")),
        ("wide.zip", 6, 2, b"ABCD"), ("sample.tar", 7, 1, b"ABCD"),
        ("sample.qoi", 10, 0, bytes.fromhex("ff000000ff00")),
        ("mixed.qoi", 10, 0, bytes.fromhex("0a141e280b131e28" + "0d162328" * 4 + "0a141e28")),
        ("split.png", 11, 0, bytes.fromhex("ff000000ff00")),
        ("sample.gif", 12, 2, bytes.fromhex("00ff00ff") * 2),
        ("sample.tif", 13, 2, bytes.fromhex("00ff00") * 2),
        ("sample.zst", 14, 0, b"ABCD"), ("sample.lzma", 15, 0, b"ABCD"),
        ("raw1", 16, 0, b"ABCD"), ("raw2", 17, 0, b"ABCD"),
        ("sample.xz", 18, 0, b"ABCD"), ("sample.br", 19, 0, b"ABCD"),
        ("sample.flac", 20, 0, bytes.fromhex("00800000ff7f0100")),
        ("sample.7z", 21, 2, b"ABCD"),
        ("two.zip", 6, 2, b"ABCD"), ("signed.zip", 6, 1, b"ABCD"),
        ("unsigned.zip", 6, 1, b"ABCD"), ("wrapped.tgz", 8, 1, b"ABCD"),
        ("wrapped.tbz", 9, 1, b"ABCD"), ("delta.xz", 18, 0, b"ABCD"),
        ("unchecked.xz", 18, 0, b"ABCD"), ("adam.png", 11, 0, bytes.fromhex("ff0000") * 2),
        ("wide.tif", 13, 1, bytes.fromhex("ff0000") * 2),
        ("packed.tif", 13, 1, bytes.fromhex("ff0000") * 2),
        ("flate.tif", 13, 1, bytes.fromhex("ff0000") * 2),
        ("folder.zip", 6, 2, b"ABCD"), ("empty.tar", 7, 2, b""),
        ("alpha.png", 11, 0, bytes.fromhex("ff00008000ff00ff")),
        ("interlace.gif", 12, 1, bytes.fromhex("ff0000ff00ff00ff0000ffffffffffff") * 2),
        ("background.gif", 12, 3, bytes.fromhex("ff0000ff") * 2),
        ("power.xz", 18, 0, b"ABCD" + bytes.fromhex("48000001")),
        ("reset.lzma2", 17, 0, b"A" * 64 + b"B" * 64),
        ("compressed.zst", 14, 0, b"ABCD" * 16),
        ("compressed.br", 19, 0, b"ABCD" * 16),
        ("variable.flac", 20, 0, bytes.fromhex("000080") + bytes(42)
         + bytes.fromhex("ffff7f") + bytes(24)),
        ("legacy.7z", 21, 1, b"ABCD"), ("separate.7z", 21, 4, b"ABCD"),
    ]
    for name, fmt, unit, expected in samples:
        data = (Path(__file__).parent / "corpus" / name).read_bytes()
        mode = fmt if fmt in (8, 9, 15, 16, 17, 19) else 0
        if not mode:
            pick(page, name, data)
            assert result()[1:3] == (fmt, 1 if fmt in (6, 7, 21) else 0), name
            page.wait_for_timeout(400)
            if name == "wide.zip":
                page.mouse.click(104, 210)
                page.wait_for_timeout(300)
                page.evaluate("resetReport()")
                page.mouse.click(105, 626)
                report, actual, status, count, verified = result()
                assert (actual, status, count, verified) == (6, 0, 4, 4)
                assert [bytes(buf) for k, buf in report["parts"] if k == 3] == [b"ABCD"]
                assert list(packet_spans(report["parts"]))
                page.wait_for_timeout(350)
                page.mouse.click(104, 162)
                page.wait_for_timeout(200)
                page.evaluate("resetReport()")
                page.mouse.click(105, 650)
                report, *values = result()
                assert values == [6, 0, 5, 5], values
                assert [bytes(buf) for k, buf in report["parts"] if k == 3] == [b"first"]
            if name in ("sample.qoi", "split.png", "sample.flac"):
                await_preview(page, name)
        for payload in (data[:5], data):
            generation += 1
            page.evaluate("openProbe", [list(payload), mode, str(generation),
                                         [unit, 4096, 3, 0, 2, -1, -1]])
            report, actual, status, count, verified = result()
            if payload != data:
                assert status != 0, name
                if fmt == 20:
                    header = bytes(report["parts"][0][1])
                    size, = struct.unpack_from("<I", header, 148)
                    description = header[152:152 + size]
                    assert b"Hz" not in description and b"PCM" not in description
                continue
            assert (actual, status, count) == (fmt, 0, len(expected)), (name, actual, status, count)
            assert b"".join(bytes(buf) for k, buf in report["parts"] if k == 3) == expected, name
            checked = name == "flate.tif" or (fmt in (6, 8, 9, 11, 14, 18, 20, 21)
                                               and name != "unchecked.xz")
            assert verified == (count if checked else 0), name
            header = bytes(report["parts"][0][1])
            consumed, logical_bits = struct.unpack_from("<QQ", header, 48)
            if fmt in (7, 8, 9, 12):
                assert consumed == len(data) and 0 < logical_bits <= 8 * consumed, name
            if fmt in (6, 13, 21):
                assert 0 < consumed < len(data) and 0 < logical_bits <= 8 * consumed, name
            selected, = struct.unpack_from("<I", header, 128)
            assert selected == unit, name
            framing, packets, unknown, wire_size = wire_stats(header)
            assert framing + packets + unknown == wire_size * 8 == len(data) * 8, name
            assert 0 < report["metrics"]["heap"] <= 128 << 20
    for name, fmt, unit, width, height in (("large.png", 11, 0, 4096, 2160),
                                           ("mixed.tif", 13, 2, 4096, 1440),
                                           ("mixed.tif", 13, 3, 3000, 1100)):
        generation += 1
        data = (corpus_root / name).read_bytes()
        page.evaluate("openProbe", [list(data), fmt, str(generation),
                                    [unit, 4096, 3, 0, 2, -1, -1]])
        report, *values = result()
        assert values == [fmt, 7, 0, 0], (name, unit, values)
        header = bytes(report["parts"][0][1])
        assert struct.unpack_from("<IIIII", header, 128) == (unit, width, height, 0, 0)
        assert any(k == 2 for k, _ in report["parts"])
    # The 8 MiB raster and its filtered child fit the browser's 32 MiB
    # work allowance even though together they exceed the raster cap.
    generation += 1
    data = (corpus_root / "trace.png").read_bytes()
    # Add four file pages beyond the first one for interleaved byte navigation.
    ancillary = b"tEXtNote\0" + b"a" * (4 << 16)
    data = (data[:33] + struct.pack(">I", len(ancillary) - 4) + ancillary
            + struct.pack(">I", zlib.crc32(ancillary)) + data[33:])
    page.evaluate("openProbe", [list(data), 11, str(generation)])
    page.wait_for_function("window.report?.done", timeout=20000)
    header = bytes(page.evaluate("report.parts[0][1]"))
    assert struct.unpack_from("<II", header, 8) == (11, 0)
    assert struct.unpack_from("<QQ", header, 80) == (8 << 20, 8 << 20)
    assert wire_stats(header)[1] > 0
    # Supersede an expensive last-pixel replay while it is yielding. All four
    # same-generation file page slots must receive a response during the switch.
    def query(number, x, y, tile):
        return list(struct.pack("<QQQIIIIIQIIIIIIIQ", generation, generation, number,
                                x, y, 0, 0, 0, 0, 0, 0, tile, tile, 1, 1, 1, 2**64 - 1))

    page.evaluate("""([id, first, second]) => {
        report.pages = [];
        const receive = ({data}) => {
            if (data.id !== id || data.type !== 'batch') return;
            if (data.kind === 5) report.pages.push([data.offset,data.bytes.length,data.bytes[0]]);
            if (data.kind === 7 && data.request === '2') report.replaced = true;
            if (report.pages.length === 4 && report.replaced)
                probe.removeEventListener('message', receive);
        };
        probe.addEventListener('message', receive);
        const request = (number, bytes) =>
            probe.postMessage({type:'png',id,version:2,pngVersion:3,request:String(number),
                               bytes:new Uint8Array(bytes)});
        request(1, first);
        setTimeout(() => {
            request(2, second);
            for (let i=1;i<=4;++i)
                probe.postMessage({type:'page',version:2,id,offset:i*65536});
        }, 12);
    }""", [str(generation), query(1, 2047, 1023, 512), query(2, 0, 0, 0)])
    page.wait_for_function("report.replaced && report.pages.length === 4", timeout=15000)
    assert page.evaluate("report.pages") == [
        [i, len(data[i:i+65536]), data[i]] for i in range(65536, 5*65536, 65536)]
    print("Expanded corpus, replay replacement and file pages passed", len(samples))
    # The second solid entry follows an 8 MiB prefix. Allow the worker
    # to enter folder decoding before cancelling and replacing the session.
    solid = (corpus_root / "prefix.7z").read_bytes()
    page.evaluate("openProbe", [list(solid), 21, "solid", [2, 0, 3, 0, 2, -1, -1]])
    page.wait_for_function("window.report?.delay >= 0", timeout=5000)
    assert not page.evaluate("report.done")
    assert inspect(bytes.fromhex(corpus[0][0]))[4] == 4
    expansion = zlib.compress(bytes(33 << 20))
    page.evaluate("openProbe", [list(expansion), 0, "999"])
    page.wait_for_function("window.report?.delay >= 0", timeout=5000)
    delay = page.evaluate("report.delay")
    assert inspect(bytes.fromhex(corpus[0][0]))[4] == 4
    limited, _, status, _, _ = inspect(expansion)
    assert status == 7
    metrics = limited["metrics"]
    assert 0 < metrics["heap"] <= 128 << 20 and 0 < metrics["stack"] < 1 << 20
    assert metrics["copied"] > 0
    heaps = []
    for _ in range(10):
        report, _, _, _, count = inspect(bytes.fromhex(corpus[0][0]))
        assert count == 4
        heaps.append(report["metrics"]["heap"])
    assert len(set(heaps)) == 1
    print("Expansion heap", metrics["heap"], "sampled stack", metrics["stack"],
          "input copies", metrics["copied"], "reopens", heaps[-1], "cancel ms", round(delay, 2))
    assert not categories and not failures and not page.evaluate("errors"), (categories, failures)
    print(engine.name, browser.version, "startup ms", round(startup), "first page ms",
          round(report["first"], 2), "post-start requests", len(categories))
    page.close()
    faults(browser, url)
    browser.close()


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[2] not in ("firefox", "chromium"):
        sys.exit("Expected firefox or chromium")
    directory = Path(sys.argv[1] if len(sys.argv) > 1 else "out/build/wasm").resolve()
    server = ThreadingHTTPServer(("127.0.0.1", 0), partial(QuietHandler, directory=directory))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with sync_playwright() as playwright:
        for engine in (playwright.firefox, playwright.chromium):
            if len(sys.argv) > 2 and engine.name != sys.argv[2]:
                continue
            run(engine, f"http://127.0.0.1:{server.server_port}/dacoviewer.html")
    server.shutdown()
