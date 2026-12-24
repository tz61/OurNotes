// The system's own translation (iOS 18 and later), on the device: called from system_translation.mm.
import NaturalLanguage
import SwiftUI
import Translation
import UIKit

private struct Failure: LocalizedError {
    let errorDescription: String?
    init(_ words: String) { errorDescription = words }
}

// A session is only given to a view that is shown: this one is one point large and has nothing
// in it. (The system asks from it whether a language may be downloaded.)
@available(iOS 18.0, *)
private struct Work: View {
    let text: String
    let into: TranslationSession.Configuration
    let done: (Result<String, Error>) -> Void
    var body: some View {
        Color.clear.translationTask(into) { session in
            do {
                done(.success(try await session.translate(text).targetText))
            } catch {
                done(.failure(error))
            }
        }
    }
}

@available(iOS 18.0, *)
@MainActor
private func translate(_ text: String, from: Locale.Language, to: Locale.Language) async throws -> String {
    guard await LanguageAvailability().status(from: from, to: to) != .unsupported else {
        func name(_ l: Locale.Language) -> String {
            Locale(identifier: "en").localizedString(forIdentifier: l.minimalIdentifier) ?? l.minimalIdentifier
        }
        throw Failure("This device does not translate from \(name(from)) into \(name(to)).")
    }
    let window = UIApplication.shared.connectedScenes.compactMap { ($0 as? UIWindowScene)?.windows }.joined()
        .first { $0.rootViewController != nil }
    guard let parent = window?.rootViewController else { throw Failure("The app is not in front.") }
    var host: UIViewController?
    defer {
        host?.willMove(toParent: nil)
        host?.view.removeFromSuperview()
        host?.removeFromParent()
    }
    return try await withCheckedThrowingContinuation { (goesOn: CheckedContinuation<String, Error>) in
        var ended = false
        let shown = UIHostingController(rootView: Work(text: text, into: .init(source: from, target: to)) { result in
            DispatchQueue.main.async {  // (once, whatever the view does)
                if !ended {
                    ended = true
                    goesOn.resume(with: result)
                }
            }
        })
        shown.view.frame = CGRect(x: 0, y: 0, width: 1, height: 1)
        shown.view.backgroundColor = .clear
        shown.view.isUserInteractionEnabled = false
        parent.addChild(shown)
        parent.view.addSubview(shown.view)
        shown.didMove(toParent: parent)
        host = shown
    }
}

// The language of a text, as "en" or "zh-Hans"; nil: not to be told. A word alone is rarely
// clear: one of the user's own languages then.
private func language(of text: String) -> String? {
    let recognizer = NLLanguageRecognizer()
    var usual: [NLLanguage: Double] = [.english: 0.5]
    for code in Locale.preferredLanguages {
        let own = Locale.Language(identifier: code)
        if let name = own.languageCode?.identifier {
            usual[NLLanguage(name == "zh" ? "zh-\(own.script?.identifier ?? "Hans")" : name), default: 0] += 0.3
        }
    }
    recognizer.languageHints = usual
    recognizer.processString(text)
    return recognizer.dominantLanguage?.rawValue
}

// `done` is called once, on any thread: with the translation and the language of the text, or
// with what went wrong.
@_cdecl("ournotes_system_translate")
public func systemTranslate(_ text: UnsafePointer<CChar>, _ target: UnsafePointer<CChar>, _ context: UnsafeMutableRawPointer,
                            _ done: @escaping @convention(c) (UnsafeMutableRawPointer, UnsafePointer<CChar>?, UnsafePointer<CChar>?, UnsafePointer<CChar>?) -> Void) {
    let text = String(cString: text), target = Locale.Language(identifier: String(cString: target))
    let source = language(of: text) ?? "en"
    let from = Locale.Language(identifier: source)
    // (the same: there is nothing to do, and no session for it)
    if from.languageCode == target.languageCode, from.languageCode?.identifier != "zh" || from.maximalIdentifier == target.maximalIdentifier {
        done(context, text, source, nil)
        return
    }
    guard #available(iOS 18.0, *) else {
        done(context, nil, source, "Translating needs iOS 18 or later.")
        return
    }
    Task { @MainActor in
        do {
            done(context, try await translate(text, from: from, to: target), source, nil)
        } catch {
            done(context, nil, source, error.localizedDescription)
        }
    }
}
