#include "CommandHistory.h"

#include <algorithm>

CommandHistory::CommandHistory(std::size_t capacity)
	: capacity_(capacity) {
}

void CommandHistory::Add(const wxString& command) {
	if (capacity_ == 0) return;
	const auto existing = std::find(commands_.begin(), commands_.end(), command);
	if (existing != commands_.end()) commands_.erase(existing);
	if (commands_.size() == capacity_) commands_.erase(commands_.begin());
	commands_.push_back(command);
	ResetNavigation();
}

wxString CommandHistory::Previous(const wxString& currentDraft) {
	if (commands_.empty()) return currentDraft;
	if (index_ == commands_.size()) draft_ = currentDraft;
	if (index_ > 0) --index_;
	return commands_[index_];
}

wxString CommandHistory::Next(const wxString& currentValue) {
	if (commands_.empty()) return currentValue;
	if (index_ < commands_.size()) ++index_;
	return index_ == commands_.size() ? draft_ : commands_[index_];
}

void CommandHistory::ResetNavigation() {
	index_ = commands_.size();
	draft_.clear();
}
