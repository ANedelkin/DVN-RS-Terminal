#include "TerminalHistoryView.h"

#include <wx/clipbrd.h>
#include <wx/cursor.h>
#include <wx/dataobj.h>
#include <wx/font.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>

namespace {

const wxColour TX_TEXT(0, 82, 170);
const wxColour RX_TEXT(0, 125, 70);
const wxColour STATUS_TEXT(112, 55, 155);
const wxColour ERROR_TEXT(195, 25, 40);

enum {
	ID_COPY_SELECTED = wxID_HIGHEST + 1,
	ID_COPY_ALL,
	ID_CLEAR
};

} // namespace

TerminalHistoryView::TerminalHistoryView(wxWindow* parent)
	: wxTextCtrl(parent, wxID_ANY, wxEmptyString, wxDefaultPosition,
		wxDefaultSize, wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH) {
	wxFont terminalFont = GetFont();
	terminalFont.SetFamily(wxFONTFAMILY_TELETYPE);
	terminalFont.SetPointSize(terminalFont.GetPointSize() + 1);
	SetFont(terminalFont);

	Bind(wxEVT_KEY_DOWN, &TerminalHistoryView::OnKeyDown, this);
	Bind(wxEVT_CONTEXT_MENU, &TerminalHistoryView::OnContextMenu, this);
	Bind(wxEVT_MENU, &TerminalHistoryView::OnCopySelected, this,
		ID_COPY_SELECTED);
	Bind(wxEVT_MENU, &TerminalHistoryView::OnCopyAll, this, ID_COPY_ALL);
	Bind(wxEVT_MENU, &TerminalHistoryView::OnClear, this, ID_CLEAR);
}

void TerminalHistoryView::AppendTransmit(
	std::span<const unsigned char> bytes) {
	AppendBytes(RowType::Transmit, bytes);
}

void TerminalHistoryView::AppendReceive(
	std::span<const unsigned char> bytes) {
	AppendBytes(RowType::Receive, bytes);
}

void TerminalHistoryView::AppendStatus(const wxString& text) {
	AppendMessage(RowType::Status, text);
}

void TerminalHistoryView::AppendError(const wxString& text) {
	AppendMessage(RowType::Error, text);
}

void TerminalHistoryView::ResetStreamBoundaries() {
	transmitEndedWithCarriageReturn_ = false;
	receiveEndedWithCarriageReturn_ = false;
}

void TerminalHistoryView::AppendBytes(RowType type,
	std::span<const unsigned char> bytes) {
	const wxColour normal = type == RowType::Transmit ? TX_TEXT : RX_TEXT;
	bool& previousWasCarriageReturn = type == RowType::Transmit
		? transmitEndedWithCarriageReturn_
		: receiveEndedWithCarriageReturn_;

	for (const unsigned char byte : bytes) {
		// Treat CRLF as one line ending, including when split across chunks.
		if (byte == '\n' && previousWasCarriageReturn) {
			previousWasCarriageReturn = false;
			continue;
		}
		previousWasCarriageReturn = byte == '\r';

		StartRow(type);
		if (byte == '\r' || byte == '\n') {
			AppendText("\n");
			atLineStart_ = true;
			continue;
		}

		const char character = static_cast<char>(byte);
		AppendStyled(wxString::From8BitData(&character, 1), normal);
	}
	ShowPosition(GetLastPosition());
}

void TerminalHistoryView::AppendMessage(RowType type, const wxString& text) {
	StartRow(type);
	AppendStyled(text, type == RowType::Error ? ERROR_TEXT : STATUS_TEXT);
	AppendText("\n");
	atLineStart_ = true;
	ShowPosition(GetLastPosition());
}

void TerminalHistoryView::StartRow(RowType type) {
	if (!atLineStart_ && currentRowType_ != type) {
		AppendText("\n");
		atLineStart_ = true;
	}
	if (!atLineStart_) return;

	wxString prefix;
	wxColour colour;
	switch (type) {
	case RowType::Transmit:
		prefix = "TX: ";
		colour = TX_TEXT;
		break;
	case RowType::Receive:
		prefix = "RX: ";
		colour = RX_TEXT;
		break;
	case RowType::Status:
		prefix = "STATUS: ";
		colour = STATUS_TEXT;
		break;
	case RowType::Error:
		prefix = "ERROR: ";
		colour = ERROR_TEXT;
		break;
	default:
		return;
	}

	const bool showLabel = currentRowType_ != type;
	AppendStyled(showLabel ? prefix : wxString(' ', prefix.length()), colour,
		showLabel);
	atLineStart_ = false;
	currentRowType_ = type;
}

void TerminalHistoryView::AppendStyled(const wxString& text,
	const wxColour& colour, bool bold) {
	wxFont font = GetFont();
	font.SetWeight(bold ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL);
	SetDefaultStyle(wxTextAttr(colour, wxNullColour, font));
	AppendText(text);
}

void TerminalHistoryView::ResetFormattingState() {
	currentRowType_ = RowType::None;
	atLineStart_ = true;
	ResetStreamBoundaries();
}

void TerminalHistoryView::OnKeyDown(wxKeyEvent& event) {
	if (event.ControlDown() && event.ShiftDown() && !event.AltDown() &&
		event.GetKeyCode() == 'C') {
		CopyAll();
		return;
	}

	// Selecting the entire terminal log currently destabilizes the application.
	// Keep Ctrl+A disabled until selection handling is fixed separately.
	if (event.ControlDown() && event.GetKeyCode() == 'A') return;
	event.Skip();
}

void TerminalHistoryView::OnContextMenu(wxContextMenuEvent&) {
	long selectionStart = 0;
	long selectionEnd = 0;
	GetSelection(&selectionStart, &selectionEnd);

	wxMenu menu;
	menu.Append(ID_COPY_SELECTED, "Copy selected\tCtrl+C");
	menu.Enable(ID_COPY_SELECTED, selectionStart != selectionEnd);
	menu.Append(ID_COPY_ALL, "Copy all\tCtrl+Shift+C");
	menu.Enable(ID_COPY_ALL, !IsEmpty());
	menu.AppendSeparator();
	menu.Append(ID_CLEAR, "Clear history...");
	menu.Enable(ID_CLEAR, !IsEmpty());

	// Set the cursor after Windows enters its native menu loop.
	menu.Bind(wxEVT_MENU_OPEN, [](wxMenuEvent& event) {
		wxSetCursor(wxCursor(wxCURSOR_ARROW));
		event.Skip();
	});
	PopupMenu(&menu);
}

void TerminalHistoryView::OnCopySelected(wxCommandEvent&) {
	Copy();
}

void TerminalHistoryView::CopyAll() {
	if (IsEmpty() || !wxTheClipboard->Open()) return;
	wxTheClipboard->SetData(new wxTextDataObject(GetValue()));
	wxTheClipboard->Close();
}

void TerminalHistoryView::OnCopyAll(wxCommandEvent&) {
	CopyAll();
}

void TerminalHistoryView::OnClear(wxCommandEvent&) {
	const int answer = wxMessageBox(
		"Clear all terminal history? This cannot be undone.",
		"Clear history", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
	if (answer != wxYES) return;

	Clear();
	ResetFormattingState();
}
