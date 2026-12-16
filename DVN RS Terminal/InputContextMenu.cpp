#include "InputContextMenu.h"

#include <wx/menu.h>
#include <wx/textctrl.h>

void ShowInputContextMenu(wxTextCtrl& input) {
	long selectionStart = 0;
	long selectionEnd = 0;
	input.GetSelection(&selectionStart, &selectionEnd);
	const bool hasSelection = selectionStart != selectionEnd;

	wxMenu menu;
	menu.Append(wxID_UNDO, "Undo\tCtrl+Z");
	menu.Enable(wxID_UNDO, input.CanUndo());
	menu.AppendSeparator();
	menu.Append(wxID_CUT, "Cut\tCtrl+X");
	menu.Enable(wxID_CUT, hasSelection && input.IsEditable());
	menu.Append(wxID_COPY, "Copy\tCtrl+C");
	menu.Enable(wxID_COPY, hasSelection);
	menu.Append(wxID_PASTE, "Paste\tCtrl+V");
	menu.Enable(wxID_PASTE, input.CanPaste());
	menu.Append(wxID_DELETE, "Delete");
	menu.Enable(wxID_DELETE, hasSelection && input.IsEditable());
	menu.AppendSeparator();
	menu.Append(wxID_SELECTALL, "Select All\tCtrl+A");
	menu.Enable(wxID_SELECTALL, !input.IsEmpty());

	menu.Bind(wxEVT_MENU, [&input](wxCommandEvent&) { input.Undo(); },
		wxID_UNDO);
	menu.Bind(wxEVT_MENU, [&input](wxCommandEvent&) { input.Cut(); },
		wxID_CUT);
	menu.Bind(wxEVT_MENU, [&input](wxCommandEvent&) { input.Copy(); },
		wxID_COPY);
	menu.Bind(wxEVT_MENU, [&input](wxCommandEvent&) { input.Paste(); },
		wxID_PASTE);
	menu.Bind(wxEVT_MENU,
		[&input, selectionStart, selectionEnd](wxCommandEvent&) {
			input.Remove(selectionStart, selectionEnd);
		}, wxID_DELETE);
	menu.Bind(wxEVT_MENU, [&input](wxCommandEvent&) { input.SelectAll(); },
		wxID_SELECTALL);

	input.PopupMenu(&menu);
}
