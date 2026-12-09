namespace ProjectDFSDGitManager;

// Draggable borders between the panes inside the window (2026-12-09, user: "그 안의 창들도 키우고 줄이는게 가능했으면").
// A list and the box below it share a SplitContainer, so the border between them can be dragged:
// changed files ↔ stage buttons + commit message, commit list ↔ commit details, PR list ↔ PR details.
// (The log at the bottom keeps its fixed height; "로그 보기" shows or hides it.)
internal sealed partial class ManagerForm
{
    internal int SplitterCount { get; private set; }
    internal int LogHeight => output.Height;
    internal string LogState => $"보임 {output.Visible}, 높이 {output.Height}, 부모 {output.Parent?.GetType().Name}, 칸 {rootLayout?.GetCellPosition(output)}, 행 {(rootLayout != null && rootLayout.RowStyles.Count > 3 ? rootLayout.RowStyles[3].SizeType + ":" + rootLayout.RowStyles[3].Height : "-")}, 행높이 {string.Join("/", rootLayout?.GetRowHeights() ?? [])}, Dock {output.Dock}";

    private SplitContainer NewSplit(float topShare)
    {
        var split = new SplitContainer { Dock = DockStyle.Fill, Orientation = Orientation.Horizontal, SplitterWidth = S(8), Margin = Padding.Empty, Panel1MinSize = S(60), Panel2MinSize = S(60) };
        // Keep the top pane at `share` of the height whenever the size changes (the window grows after construction, so a
        // distance set once early would be wrong). Dragging the border sets a new share that is kept from then on.
        var share = topShare; var setting = false;
        void Place()
        {
            if (split.Height <= split.Panel1MinSize + split.Panel2MinSize + split.SplitterWidth) return;
            setting = true;
            try { split.SplitterDistance = Math.Clamp((int)(split.Height * share), split.Panel1MinSize, split.Height - split.Panel2MinSize - split.SplitterWidth); }
            finally { setting = false; }
        }
        split.SizeChanged += (_, _) => Place();
        split.VisibleChanged += (_, _) => { if (split.Visible) Place(); };
        split.SplitterMoved += (_, _) => { if (!setting && split.Height > 0) share = split.SplitterDistance / (float)split.Height; };
        SplitterCount++; return split;
    }

    // Replaces the rows from `top` down to `bottom` of a TableLayoutPanel with one split: `top` above the border, the
    // rest below (stacked as they were).
    private void SplitRows(Control top, float topShare, params Control[] below)
    {
        if (top.Parent is not TableLayoutPanel table) return;
        var first = table.GetCellPosition(top).Row; var last = below.Max(c => table.GetCellPosition(c).Row);
        if (first < 0 || last <= first) return;
        var split = NewSplit(topShare);
        table.Controls.Remove(top); top.Dock = DockStyle.Fill; split.Panel1.Controls.Add(top);
        Control lower;
        if (below.Length == 1) { table.Controls.Remove(below[0]); below[0].Dock = DockStyle.Fill; lower = below[0]; }
        else
        {
            var stack = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = below.Length, Margin = Padding.Empty };
            stack.ColumnStyles.Add(new(SizeType.Percent, 100));
            for (int i = 0; i < below.Length; i++)
            {
                table.Controls.Remove(below[i]);
                stack.RowStyles.Add(i == below.Length - 1 ? new RowStyle(SizeType.Percent, 100) : new RowStyle(SizeType.AutoSize));
                below[i].Dock = DockStyle.Fill; stack.Controls.Add(below[i], 0, i);
            }
            lower = stack;
        }
        split.Panel2.Controls.Add(lower);
        table.Controls.Add(split, 0, first); table.SetRowSpan(split, last - first + 1);
        // The spanned rows share the space; the split decides the real heights now.
        for (int row = first; row <= last && row < table.RowStyles.Count; row++) table.RowStyles[row] = new RowStyle(SizeType.Percent, row == first ? 100 : 0);
    }

    private void MakePaneSplitters()
    {
        if (changes.Parent is TableLayoutPanel changeTable)
        {
            Control? AtRow(int row) => changeTable.Controls.Cast<Control>().FirstOrDefault(c => changeTable.GetCellPosition(c).Row == row);
            if (AtRow(1) is Control fileActions && AtRow(2) is Control commitArea) SplitRows(changes, 0.5f, fileActions, commitArea);
        }
        SplitRows(history, 0.5f, details);
        SplitRows(pullRequests, 0.55f, pullRequestDetails);
    }

}
