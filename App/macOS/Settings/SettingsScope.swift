//
// SettingsScope.swift: which machine a group of settings affects.
//
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//

import NP2Kit
import SwiftUI

extension View {
    /// Keep secondary explanations available with a pointer or VoiceOver.
    func settingsHelp(_ text: Text) -> some View {
        help(text).accessibilityHint(text)
    }
}

/// A scope is an indication, never a way to switch the running machine.
/// A lock names the mode that has a feature, without showing a fictitious
/// setting for a device the current machine lacks.
enum SettingsScope: Equatable {
    case shared
    case machine(CoreKind)
    case unavailable(CoreKind)

    var title: String {
        switch self {
        case .shared: String(localized: "Shared", comment: "Settings applying to both machine modes")
        case .machine(let kind), .unavailable(let kind): kind.displayName
        }
    }

    var symbol: String {
        switch self {
        case .shared: "display.2"
        case .machine: "display"
        case .unavailable: "lock.fill"
        }
    }

    var help: String {
        switch self {
        case .shared: String(localized: "Changes apply to both PC-9801 and PC-9821.")
        case .machine(let kind): String(localized: "Changes apply only to \(kind.displayName) mode.")
        case .unavailable(let kind): String(localized: "Configurable only in \(kind.displayName) mode.")
        }
    }

    var isShared: Bool {
        if case .shared = self { return true }
        return false
    }
}

struct SettingsScopeLabel: View {
    let scope: SettingsScope

    var body: some View {
        HStack(spacing: 4) {
            Image(systemName: scope.symbol)
            Text(verbatim: scope.title)
        }
        .font(.callout.weight(.medium))
        .monospacedDigit()
        .foregroundStyle(scope.isShared ? Color.primary : .secondary)
        .padding(.horizontal, 6)
        .padding(.vertical, 2)
        .background(scope.isShared ? Color.accentColor.opacity(0.14) : .clear,
                    in: RoundedRectangle(cornerRadius: 5))
        .fixedSize()
        .help(scope.help)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(Text(scope.help))
    }
}

struct SettingsHeader: View {
    let title: Text
    let scope: SettingsScope

    var body: some View {
        HStack {
            title
            Spacer()
            SettingsScopeLabel(scope: scope)
        }
        .accessibilityElement(children: .combine)
        .accessibilityAddTraits(.isHeader)
    }
}

extension Section where Parent == SettingsHeader, Content: View, Footer: View {
    init(_ title: LocalizedStringResource, scope: SettingsScope, @ViewBuilder content: () -> Content,
         @ViewBuilder footer: () -> Footer = { EmptyView() }) {
        self.init(content: content, header: { SettingsHeader(title: Text(title), scope: scope) }, footer: footer)
    }
}

/// A feature of the other machine, kept in the same place as its control.
struct LockedSetting: View {
    let title: LocalizedStringResource
    let mode: CoreKind
    let help: Text?

    init(_ title: LocalizedStringResource, mode: CoreKind, help: Text? = nil) {
        self.title = title
        self.mode = mode
        self.help = help
    }

    var body: some View {
        LabeledContent {
            SettingsScopeLabel(scope: .unavailable(mode))
        } label: {
            Text(title).foregroundStyle(.secondary)
        }
        .accessibilityElement(children: .combine)
        .settingsHelp(help ?? Text(SettingsScope.unavailable(mode).help))
    }
}
