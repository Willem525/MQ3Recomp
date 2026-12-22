package main

import (
	"github.com/lxn/walk"
	. "github.com/lxn/walk/declarative"
)

const (
	launcherClientWidth  = 1140
	launcherClientHeight = 696
)

func framedSection(slot **walk.Composite, title string, width int, children []Widget) Composite {
	if title != "" {
		heading := Label{Text: title, TextColor: gold, Font: themeFont(14, true)}
		children = append([]Widget{heading}, children...)
	}
	return Composite{
		Background: surface(sectionBorder), MinSize: Size{Width: width}, StretchFactor: 1,
		Layout: launcherPathLayout{strip: frameStrip},
		Children: []Widget{Composite{
			AssignTo: slot, Background: surface(plum),
			Layout:   VBox{Margins: Margins{Left: 12, Top: 10, Right: 12, Bottom: 10}, Spacing: 7},
			Children: children,
		}},
	}
}

func setSectionEnabled(section *walk.Composite, enabled bool) {
	section.SetEnabled(enabled)
	// Walk updates individual child windows while propagating the enabled state.
	// Repaint the custom buttons once the entire section has finished updating.
	section.ForEachDescendant(func(widget walk.Widget) bool {
		if button, ok := widget.(*walk.CustomWidget); ok {
			_ = button.Invalidate()
		}
		return true
	})
}

// Fixed geometry keeps the sectors and footer controls aligned at every DPI.
type launcherStrip int

const (
	pathStrip launcherStrip = iota
	bodyStrip
	footerStrip
	frameStrip
	middleStrip
	headerStrip
)

type launcherPathLayout struct{ strip launcherStrip }

func (spec launcherPathLayout) Create() (walk.Layout, error) {
	return &launcherPathDock{Layout: walk.NewVBoxLayout(), strip: spec.strip}, nil
}

type launcherPathDock struct {
	walk.Layout
	container walk.Container
	strip     launcherStrip
}

func (layout *launcherPathDock) Container() walk.Container { return layout.container }
func (layout *launcherPathDock) SetContainer(container walk.Container) {
	layout.container = container
}

func (layout *launcherPathDock) CreateLayoutItem(ctx *walk.LayoutContext) walk.ContainerLayoutItem {
	return &launcherPathItem{ContainerLayoutItem: layout.Layout.CreateLayoutItem(ctx), strip: layout.strip}
}

type launcherPathItem struct {
	walk.ContainerLayoutItem
	strip launcherStrip
}

func (item *launcherPathItem) MinSize() walk.Size {
	if item.strip == footerStrip {
		return walk.Size{Height: walk.IntFrom96DPI(themeButtonHeight, item.Context().DPI())}
	}
	return walk.Size{}
}

// The embedded VBox supplies child items only. Its preferred height would
// measure the three side-by-side sections as if they were stacked vertically.
func (*launcherPathItem) HasHeightForWidth() bool                 { return false }
func (item *launcherPathItem) IdealSize() walk.Size               { return item.MinSize() }
func (item *launcherPathItem) MinSizeForSize(walk.Size) walk.Size { return item.MinSize() }
func (item *launcherPathItem) LayoutFlags() walk.LayoutFlags {
	if item.strip == bodyStrip {
		return walk.GrowableHorz | walk.GrowableVert | walk.GreedyVert
	}
	if item.strip == footerStrip {
		return walk.GrowableHorz
	}
	return walk.GrowableHorz | walk.GrowableVert
}

func (item *launcherPathItem) PerformLayout() []walk.LayoutResultItem {
	size := item.Geometry().ClientSize
	children := item.Children()
	dpi := item.Context().DPI()
	px := func(units int) int { return walk.IntFrom96DPI(units, dpi) }
	switch item.strip {
	case bodyStrip:
		if len(children) != 3 {
			return nil
		}
		left, right, gap := px(250), px(442), px(10)
		middle := max(0, size.Width-left-right-2*gap)
		return []walk.LayoutResultItem{
			{Item: children[0], Bounds: walk.Rectangle{Width: left, Height: size.Height}},
			{Item: children[1], Bounds: walk.Rectangle{X: left + gap, Width: middle, Height: size.Height}},
			{Item: children[2], Bounds: walk.Rectangle{X: left + middle + 2*gap, Width: right, Height: size.Height}},
		}
	case footerStrip:
		if len(children) != 4 {
			return nil
		}
		update, build, play, gap, near := px(120), px(178), px(176), px(8), px(30)
		width := max(0, size.Width-update-build-play-near-3*gap)
		buttonHeight, barHeight := px(themeButtonHeight), px(progressHeight)
		return []walk.LayoutResultItem{
			{Item: children[0], Bounds: walk.Rectangle{Y: (buttonHeight - barHeight) / 2, Width: width, Height: barHeight}},
			{Item: children[1], Bounds: walk.Rectangle{X: width + near, Width: update, Height: buttonHeight}},
			{Item: children[2], Bounds: walk.Rectangle{X: width + near + update + gap, Width: build, Height: buttonHeight}},
			{Item: children[3], Bounds: walk.Rectangle{X: width + near + update + gap + build + gap, Width: play, Height: buttonHeight}},
		}
	case frameStrip:
		if len(children) != 1 {
			return nil
		}
		border := px(1)
		return []walk.LayoutResultItem{{Item: children[0], Bounds: walk.Rectangle{
			X: border, Y: border, Width: max(0, size.Width-2*border), Height: max(0, size.Height-2*border)}}}
	case middleStrip:
		if len(children) != 2 {
			return nil
		}
		gap := px(10)
		available := max(0, size.Height-gap)
		half := available / 2
		return []walk.LayoutResultItem{
			{Item: children[0], Bounds: walk.Rectangle{Width: size.Width, Height: half}},
			{Item: children[1], Bounds: walk.Rectangle{Y: half + gap, Width: size.Width, Height: available - half}},
		}
	case headerStrip:
		if len(children) != 4 {
			return nil
		}
		iconSize, gap := px(themeButtonHeight), px(6)
		edge := 3 * (iconSize + gap)
		y := (size.Height - iconSize) / 2
		return []walk.LayoutResultItem{
			{Item: children[0], Bounds: walk.Rectangle{X: edge, Width: max(0, size.Width-2*edge), Height: size.Height}},
			{Item: children[1], Bounds: walk.Rectangle{Y: y, Width: iconSize, Height: iconSize}},
			{Item: children[2], Bounds: walk.Rectangle{X: iconSize + gap, Y: y, Width: iconSize, Height: iconSize}},
			{Item: children[3], Bounds: walk.Rectangle{X: 2 * (iconSize + gap), Y: y, Width: iconSize, Height: iconSize}},
		}
	default:
		if len(children) != 1 || !children[0].Visible() {
			return nil
		}
		// Native single-line edits need a vertical inset to center their text.
		inset := px(5)
		bounds := walk.Rectangle{Y: inset, Width: size.Width, Height: max(0, size.Height-inset)}
		return []walk.LayoutResultItem{{Item: children[0], Bounds: bounds}}
	}
}
