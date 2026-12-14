#pragma once

#include <wx/string.h>

#include <cstddef>
#include <vector>

class CommandHistory {
public:
	explicit CommandHistory(std::size_t capacity = 100);

	void Add(const wxString& command);
	wxString Previous(const wxString& currentDraft);
	wxString Next(const wxString& currentValue);
	void ResetNavigation();

private:
	std::size_t capacity_;
	std::vector<wxString> commands_;
	std::size_t index_ = 0;
	wxString draft_;
};
