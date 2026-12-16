#pragma once

#include <wx/textctrl.h>

#include <span>

class wxContextMenuEvent;
class wxKeyEvent;

class TerminalHistoryView final : public wxTextCtrl {
public:
	explicit TerminalHistoryView(wxWindow* parent);

	void AppendTransmit(std::span<const unsigned char> bytes);
	void AppendReceive(std::span<const unsigned char> bytes);
	void AppendStatus(const wxString& text);
	void AppendError(const wxString& text);
	void ResetStreamBoundaries();

private:
	enum class RowType {
		None,
		Transmit,
		Receive,
		Status,
		Error
	};

	void AppendBytes(RowType type, std::span<const unsigned char> bytes);
	void AppendMessage(RowType type, const wxString& text);
	void StartRow(RowType type);
	void AppendStyled(const wxString& text, const wxColour& colour,
		bool bold = false);
	void CopyAll();
	void ResetFormattingState();

	void OnKeyDown(wxKeyEvent& event);
	void OnContextMenu(wxContextMenuEvent& event);
	void OnCopySelected(wxCommandEvent& event);
	void OnCopyAll(wxCommandEvent& event);
	void OnClear(wxCommandEvent& event);

	RowType currentRowType_ = RowType::None;
	bool atLineStart_ = true;
	bool transmitEndedWithCarriageReturn_ = false;
	bool receiveEndedWithCarriageReturn_ = false;
};
