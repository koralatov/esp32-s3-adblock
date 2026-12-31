"""Fork-only rendered dashboard validation with the simulated device API."""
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
    server = http.server.ThreadingHTTPServer(
        ("127.0.0.1", 0), partial(http.server.SimpleHTTPRequestHandler, directory=tmp)
    )
    threading.Thread(target=server.serve_forever, daemon=True).start()
    url = f"http://127.0.0.1:{server.server_port}/index.html"
    with sync_playwright() as pw:
        for engine in (pw.chromium, pw.webkit):
            browser = engine.launch()
            for width, height in ((1280, 900), (390, 844)):
                for scheme in ("light", "dark"):
                    context = browser.new_context(
                        viewport={"width": width, "height": height}, color_scheme=scheme
                    )
                    page = context.new_page()
                    errors = []
                    page.on("pageerror", lambda error: errors.append(str(error)))
                    page.goto(url)
                    expect(page.locator("body")).to_have_attribute("data-auth", "in")
                    expect(page.locator("#deviceMac")).to_have_value("02:00:00:00:01:53")
                    page.locator('nav a[href="#settings"]').click()
                    expect(page.locator("#deviceMac")).to_be_visible()
                    assert page.locator("#deviceMac").evaluate("(e)=>e.readOnly&&!e.name")
                    assert page.locator("#cfg legend").count() == 5
                    assert page.locator("#cfg legend").first.evaluate("""e=>{
                      const s=getComputedStyle(e), h=getComputedStyle(document.querySelector('#device h3'));
                      const r=e.getBoundingClientRect(), p=e.parentElement.getBoundingClientRect();
                      return s.fontSize===h.fontSize && s.fontWeight===h.fontWeight && s.color===h.color
                          && r.top>=p.top+10 && r.left>=p.left+12;
                    }""")
                    expect(page.locator("#ipf abbr[title='Media Access Control']").first).to_be_visible()
                    expect(page.locator("a[href='https://www.rfc-editor.org/rfc/rfc8467']")).to_be_visible()
                    assert page.locator("#blTime").evaluate("""e=>{
                      const hint=e.nextElementSibling;
                      return hint.getBoundingClientRect().top>=e.getBoundingClientRect().bottom
                        && hint.textContent.includes('multiple devices');
                    }""")
                    expect(page.locator("#dev abbr[title='degrees Celsius']")).to_be_visible()
                    expect(page.locator("#dev abbr[title='mebibytes']").first).to_be_visible()
                    expect(page.locator("#dev")).to_contain_text("8\u00a0MiB")
                    assert page.locator("#dev abbr[title='degrees Celsius']").evaluate(
                        "(e)=>e.previousSibling.textContent.endsWith('\\u00a0')"
                    )
                    assert page.locator("html").get_attribute("data-theme") == scheme
                    page.evaluate("""()=>{let f=window.fetch;window.passwordPosts=0;
                      window.fetch=(path,opt)=>{if(path==='/api/password')window.passwordPosts++;return f(path,opt)}}""")
                    page.locator("#pCur").fill("current-test")
                    page.locator("#pNew").fill("replacement-test")
                    page.locator("#pSave").click()
                    expect(page.locator("#pDialog")).to_be_visible()
                    page.locator("#pRepeat").fill("wrong")
                    page.locator("#pConfirm").click()
                    expect(page.locator("#pError")).to_have_text("Passwords do not match.")
                    assert page.evaluate("window.passwordPosts") == 0
                    page.locator("#pCancel").click()
                    expect(page.locator("#pDialog")).not_to_be_visible()
                    expect(page.locator("#pNew")).to_have_value("")
                    page.locator("#pCur").fill("current-test")
                    page.locator("#pNew").fill("replacement-test")
                    page.locator("#pSave").click()
                    page.locator("#pRepeat").fill("replacement-test")
                    page.locator("#pConfirm").click()
                    expect(page.locator("#pDialog")).not_to_be_visible()
                    assert page.evaluate("window.passwordPosts") == 1
                    expect(page.locator("#pRepeat")).to_have_value("")
                    expect(page.locator("#exp")).to_have_text("Download backup")
                    expect(page.locator("#imp")).to_have_text("Restore backup")
                    with page.expect_download() as download:
                        page.locator("#exp").click()
                    assert download.value.suggested_filename.endswith(".json")
                    assert not errors, errors
                    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth+1")
                    print(f"PASS {engine.name} {width}x{height} {scheme}", flush=True)
                    context.close()
            browser.close()
    server.shutdown()
