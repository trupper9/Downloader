#include "pch.h"

#include "FormControls.h"

namespace Downloader {

ListEditor::ListEditor(winrt::Microsoft::UI::Xaml::Controls::ListView list,
                       const winrt::Microsoft::UI::Xaml::Controls::Button& add,
                       winrt::Microsoft::UI::Xaml::Controls::Button remove, Callbacks callbacks)
    : m_list(std::move(list)), m_remove(std::move(remove)), m_callbacks(std::move(callbacks))
{
    m_list.SelectionChanged([this](auto&&, auto&&) {
        m_callbacks.selected(selected());
        m_remove.IsEnabled(selected().has_value());
    });

    add.Click([this](auto&&, auto&&) {
        m_callbacks.add();
        reload();
        select(m_callbacks.count() - 1);
    });

    m_remove.Click([this](auto&&, auto&&) {
        const std::optional<size_t> index = selected();

        if (!index) {
            return;
        }

        m_callbacks.remove(*index);
        reload();
    });
}

void ListEditor::reload()
{
    m_list.Items().Clear();

    for (size_t i = 0; i < m_callbacks.count(); ++i) {
        m_list.Items().Append(winrt::box_value(winrt::hstring(m_callbacks.label(i))));
    }

    select(std::nullopt);

    if (m_callbacks.count() > 0) {
        select(0);
    }
}

void ListEditor::refreshLabel(size_t index)
{
    if (index >= m_list.Items().Size()) {
        return;
    }

    // Replacing the item would make the ListView lose the selection, so it is restored right after.
    m_list.Items().SetAt(static_cast<uint32_t>(index), winrt::box_value(winrt::hstring(m_callbacks.label(index))));
    m_list.SelectedIndex(static_cast<int32_t>(index));
}

std::optional<size_t> ListEditor::selected() const
{
    const int32_t index = m_list.SelectedIndex();

    if (index < 0) {
        return std::nullopt;
    }

    return static_cast<size_t>(index);
}

void ListEditor::select(std::optional<size_t> index)
{
    m_list.SelectedIndex(-1);

    if (index) {
        m_list.SelectedIndex(static_cast<int32_t>(*index));
    }

    m_remove.IsEnabled(index.has_value());
    m_callbacks.selected(index);
}

} // namespace Downloader
