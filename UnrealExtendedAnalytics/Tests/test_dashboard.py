"""Check the standalone acceptance report offline and optionally save screenshots."""
import argparse
from pathlib import Path
from shutil import which


def screenshot(page, path):
    if path:
        with path.open("xb") as output:
            output.write(page.screenshot(full_page=True))


def main():
    from playwright.sync_api import sync_playwright
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    parser.add_argument("overview", type=Path, nargs="?")
    parser.add_argument("comparison", type=Path, nargs="?")
    args = parser.parse_args()
    source = args.report.read_text(encoding="utf-8")
    with sync_playwright() as driver:
        browser = driver.chromium.launch(executable_path=which("chromium"), args=["--disable-gpu"])
        page = browser.new_page(viewport={"width": 1320, "height": 1060}, offline=True)
        errors, requests = [], []
        page.on("pageerror", lambda err: errors.append(str(err)))
        page.on("request", lambda req: requests.append(req.url))
        page.set_content(source)
        metrics = page.locator("#kpis").inner_text()
        assert "50%" in metrics and "40%" in metrics
        page.get_by_text("Failure rate", exact=True).click()
        assert page.locator("select#window option").count() == 2 and page.locator(".event").count() == 2
        assert "reason fall" in page.locator("#timeline").inner_text()
        page.select_option("#window", "1")
        assert "reason timeout" in page.locator("#timeline").inner_text()
        page.uncheck("#only")
        assert page.locator(".event").count() == 5
        page.select_option("#window", "0")
        screenshot(page, args.overview)

        tabs = page.locator("#tabs")
        for name, visible in [("Progression", "timeout"), ("Economy", "120"),
                              ("Funnels", "50.0%"), ("Compare builds", "+16.7 pp")]:
            tabs.get_by_text(name, exact=True).click()
            assert visible in page.locator("#list").inner_text(), (name, page.locator("#list").inner_text())
        screenshot(page, args.comparison)
        tabs.get_by_text("Sessions", exact=True).click()
        page.select_option("#build", "2")
        assert page.locator("#list>button").count() == 2
        for width in (375, 780, 1040, 1440):
            page.set_viewport_size({"width": width, "height": 800})
            for tab in page.locator("nav button").all():
                tab.click()
                assert page.evaluate("document.documentElement.scrollWidth <= window.innerWidth"), (tab.inner_text(), width)
        assert not errors and not requests, (errors, requests)
        print("All six panels, scoped timeline, both failure reasons, build B, 24 width checks and offline isolation passed")
        browser.close()


if __name__ == "__main__":
    main()
