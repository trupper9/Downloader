#ifndef DOWNLOADER_APP_FORM_CONTROLS_H
#define DOWNLOADER_APP_FORM_CONTROLS_H

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Downloader {

// ComboBox with typed values: shows labels and returns the chosen value.
template <typename Value>
class Choice {
public:
    using Option = std::pair<std::wstring, Value>;

    Choice() = default;
    Choice(winrt::Microsoft::UI::Xaml::Controls::ComboBox box, std::vector<Option> options)
        : m_box(std::move(box)), m_options(std::move(options))
    {
        for (const Option& option : m_options) {
            m_box.Items().Append(winrt::box_value(winrt::hstring(option.first)));
        }
    }

    void set(const Value& value)
    {
        for (size_t i = 0; i < m_options.size(); ++i) {
            if (m_options[i].second == value) {
                m_box.SelectedIndex(static_cast<int32_t>(i));
                return;
            }
        }

        m_box.SelectedIndex(0);
    }

    Value get() const
    {
        const int32_t index = m_box.SelectedIndex();

        if (index < 0 || static_cast<size_t>(index) >= m_options.size()) {
            return m_options.front().second;
        }

        return m_options[static_cast<size_t>(index)].second;
    }

    winrt::Microsoft::UI::Xaml::Controls::ComboBox box() const
    {
        return m_box;
    }

private:
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_box{nullptr};
    std::vector<Option> m_options;
};

// Editable list (New / Delete) tied to a vector of the caller: the selection feeds a
// form next to it, and the form writes back into the selected item.
class ListEditor {
public:
    struct Callbacks {
        std::function<size_t()> count;
        std::function<std::wstring(size_t)> label;
        std::function<void()> add;
        std::function<void(size_t)> remove;
        std::function<void(std::optional<size_t>)> selected;  // empty = nothing selected
    };

    ListEditor(winrt::Microsoft::UI::Xaml::Controls::ListView list, const winrt::Microsoft::UI::Xaml::Controls::Button& add,
               winrt::Microsoft::UI::Xaml::Controls::Button remove, Callbacks callbacks);
    // The list events keep `this`: the editor cannot be copied or moved.
    ListEditor(const ListEditor&) = delete;
    ListEditor& operator=(const ListEditor&) = delete;

    void reload();                   // rebuilds the whole list
    void refreshLabel(size_t index);  // updates only the text of one item
    std::optional<size_t> selected() const;

private:
    void select(std::optional<size_t> index);

    winrt::Microsoft::UI::Xaml::Controls::ListView m_list{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button m_remove{nullptr};
    Callbacks m_callbacks;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_FORM_CONTROLS_H
