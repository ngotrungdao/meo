import XCTest

// iPhone 17 Pro, US software keyboard, portrait. Install Workbench first.
final class Keyboard: XCTestCase {
    @MainActor func testWorkbench() {
        continueAfterFailure = false
        let app = XCUIApplication(bundleIdentifier: "org.meo.workbench")
        app.launchEnvironment["WB_MARK"] = "1"
        app.launch()
        sleep(2)
        let keyboard = app.keyboards.firstMatch
        func tap(_ x: CGFloat, _ y: CGFloat) {
            app.coordinate(withNormalizedOffset: CGVector(dx: x, dy: y)).tap()
        }
        tap(0.18, 0.244)
        tap(0.60, 0.132)
        XCTAssertTrue(keyboard.waitForExistence(timeout: 15))
        tap(0.45, 0.238)
        // On a fresh US keyboard QuickPath covers keys that XCTest can
        // already find. Dismiss its tutorial only inside Workbench.
        let tutorial = app.buttons["Continue"].firstMatch
        if tutorial.waitForExistence(timeout: 3) {
            XCTAssertGreaterThan(tutorial.frame.midY, keyboard.frame.minY)
            tutorial.tap()
            XCTAssertTrue(tutorial.waitForNonExistence(timeout: 5))
        }
        let letter = keyboard.keys.matching(NSPredicate(format: "label ==[c] %@", "a")).firstMatch
        let space = keyboard.keys["space"]
        for key in [letter, space] {
            XCTAssertTrue(key.waitForExistence(timeout: 15))
            XCTAssertTrue(key.wait(for: \.isHittable, toEqual: true, timeout: 10))
            key.tap()
        }
        sleep(1)
        tap(0.25, 0.315)
        tap(0.75, 0.315)
        tap(0.15, 0.132)
        XCTAssertTrue(keyboard.waitForNonExistence(timeout: 5))
        XCUIDevice.shared.orientation = .landscapeLeft
        sleep(1)
        XCTAssertGreaterThan(app.frame.width, app.frame.height)
        XCUIDevice.shared.orientation = .portrait
        sleep(1)
        XCTAssertLessThan(app.frame.width, app.frame.height)
        XCUIDevice.shared.press(.home)
        app.activate()
        sleep(2)
        tap(0.18, 0.244)
        tap(0.5, 0.447)
        sleep(2)
        tap(0.18, 0.244)
        tap(0.5, 0.447)
    }
}
