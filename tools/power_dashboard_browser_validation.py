"""Temporary fork-only test of the firmware dashboard in real browser engines."""
import http.server
import pathlib
import tempfile
import threading
from functools import partial
from playwright.sync_api import sync_playwright, expect
from build_demo import build

with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    build(root, "0.10.0")
    app = (root / "app.js").read_text()
    # The USB integration has this extra update URL guard, but otherwise shares the same page.
    needle = "async function checkUpdate(){upd=null;$('upFlash').hidden=true;$('upCheck').hidden=true;updState('↻','Checking for updates…');"
    replacement = needle + "\n if(!last.updateUrl){updState('✓','Manual updates');return}"
    assert app.count(needle) == 1
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), partial(http.server.SimpleHTTPRequestHandler, directory=tmp))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{server.server_port}/index.html"
    with sync_playwright() as pw:
        for engine in (pw.chromium, pw.webkit):
            browser = engine.launch()
            for variant, script in [("devkit", app), ("usb-a", app.replace(needle, replacement))]:
                (root / "app.js").write_text(script)
                for width, height in ((1280, 900), (390, 844)):
                    context = browser.new_context(viewport={"width": width, "height": height})
                    page = context.new_page()
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    page.goto(url)
                    power = page.locator("#power")
                    speed = page.locator("#cpuSpeed")
                    expect(page.locator("#powerNow")).to_contain_text("240 MHz")
                    page.locator('nav a[href="#settings"]').click()
                    expect(power).to_be_visible()
                    expect(speed).to_be_visible()
                    speed.scroll_into_view_if_needed()
                    expect(speed).to_be_in_viewport()
                    assert power.evaluate("(el) => el.nextElementSibling.querySelector('legend').textContent") == "Time & scheduled reboot"
                    peer = page.locator("#cfg fieldset").first
                    assert abs(power.bounding_box()["width"] - peer.bounding_box()["width"]) <= 2
                    if width > 700:
                        assert power.bounding_box()["width"] < page.locator("#cfg").bounding_box()["width"]
                    assert "Test DNS" not in power.inner_text()
                    def check_health(expected):
                        health = page.locator("#dev dl")
                        expect(health.locator("dt").filter(has_text="Power profile")).to_be_visible()
                        rows = health.evaluate("(dl) => [...dl.querySelectorAll('dt')].map(dt => [dt.textContent, dt.nextElementSibling.textContent, getComputedStyle(dt).paddingLeft])")
                        i = next(i for i, row in enumerate(rows) if row[0] == "Power profile")
                        assert rows[i+1][0:2] == ["CPU speed", expected + " MHz"]
                        assert rows[i+2][0:2] == ["Wi-Fi modem sleep", "off"]
                        assert rows[i+1][2] == rows[i+2][2] == "12px"
                    check_health("240")
                    expect(speed).to_have_value("240")
                    speed.select_option("160")
                    page.locator("#cfg button.primary").click()
                    expect(page.locator("#powerNow")).to_contain_text("160 MHz")
                    expect(speed).to_have_value("160")
                    check_health("160")
                    page.reload()
                    expect(page.locator("#powerNow")).to_contain_text("160 MHz")
                    expect(speed).to_have_value("160")
                    check_health("160")
                    speed.select_option("240")
                    page.locator("#cfg button.primary").click()
                    expect(page.locator("#powerNow")).to_contain_text("240 MHz")
                    assert not errors, errors
                    print(f"PASS {engine.name} {variant} {width}x{height}", flush=True)
                    context.close()
            browser.close()
    server.shutdown()
