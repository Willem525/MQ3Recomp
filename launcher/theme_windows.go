package main

import (
	"fmt"
	"image"
	"image/color"
	"math"
	"strings"
	"syscall"
	"time"
	"unsafe"

	"github.com/lxn/walk"
	. "github.com/lxn/walk/declarative"
	"github.com/lxn/win"
	"golang.org/x/sys/windows"
)

var (
	plum          = walk.RGB(27, 19, 39)
	panel         = walk.RGB(58, 37, 71)
	field         = walk.RGB(43, 29, 55)
	cream         = walk.RGB(252, 240, 218)
	gold          = walk.RGB(237, 190, 89)
	brass         = walk.RGB(167, 120, 66)
	muted         = walk.RGB(192, 169, 191)
	sectionBorder = walk.RGB(105, 76, 112)
)

var headerAnimationStart = time.Now()

func surface(color walk.Color) SolidColorBrush { return SolidColorBrush{Color: color} }

const (
	themeFontFamily   = "Trebuchet MS"
	themeButtonHeight = 34
	themeHeaderHeight = 68
)

func themeFont(size int, bold bool) Font {
	return Font{Family: themeFontFamily, PointSize: size, Bold: bold}
}

func roundFill(canvas *walk.Canvas, bounds walk.Rectangle, color walk.Color, diameter int) error {
	if bounds.Width <= 0 || bounds.Height <= 0 {
		return nil
	}
	brush, err := walk.NewSolidColorBrush(color)
	if err != nil {
		return err
	}
	defer brush.Dispose()
	diameter = min(diameter, bounds.Width, bounds.Height)
	return canvas.FillRoundedRectanglePixels(brush, bounds, walk.Size{Width: diameter, Height: diameter})
}

func paintBackground(widget *walk.CustomWidget, canvas *walk.Canvas, bounds walk.Rectangle) error {
	if parent := widget.Parent(); parent != nil {
		if brush, ok := parent.Background().(*walk.SolidColorBrush); ok {
			return canvas.FillRectanglePixels(brush, bounds)
		}
	}
	return fill(canvas, bounds, plum)
}

func themeHeader(slot **walk.CustomWidget) CustomWidget {
	return CustomWidget{
		AssignTo: slot, MinSize: Size{Height: themeHeaderHeight}, MaxSize: Size{Height: themeHeaderHeight},
		Accessibility: Accessibility{Name: "MagicalQuest3 Recomp"},
		Font:          Font{Family: "Gabriola", PointSize: 34, Bold: true}, PaintMode: PaintBuffered, InvalidatesOnResize: true,
		PaintPixels: func(canvas *walk.Canvas, _ walk.Rectangle) error {
			widget := *slot
			bounds := widget.ClientBoundsPixels()
			if err := paintBackground(widget, canvas, bounds); err != nil {
				return err
			}
			const title = "MagicalQuest3 Recomp"
			const centered = walk.TextCenter | walk.TextVCenter | walk.TextSingleLine
			textBounds := bounds
			textBounds.Y -= widget.IntFrom96DPI(16)
			if err := canvas.DrawTextPixels(title, widget.Font(), gold, textBounds, centered); err != nil {
				return err
			}
			measured, _, err := canvas.MeasureTextPixels(title, widget.Font(), textBounds, walk.TextSingleLine)
			if err != nil {
				return err
			}
			elapsed := time.Since(headerAnimationStart).Milliseconds() % 7000
			if elapsed >= 350 && elapsed < 1700 {
				start := (bounds.Width - measured.Width) / 2
				travel := float64(elapsed-350) / 1350 * float64(measured.Width)
				for i := 0; i < len(title); i++ {
					prefix, _, err := canvas.MeasureTextPixels(title[:i], widget.Font(), textBounds, walk.TextSingleLine)
					if err != nil {
						return err
					}
					next, _, err := canvas.MeasureTextPixels(title[:i+1], widget.Font(), textBounds, walk.TextSingleLine)
					if err != nil {
						return err
					}
					center := float64(prefix.Width+next.Width) / 2
					strength := max(0.0, 1.0-math.Abs(center-travel)/float64(widget.IntFrom96DPI(46)))
					if strength <= 0 || title[i] == ' ' {
						continue
					}
					shine := walk.RGB(uint8(float64(gold.R())+strength*11),
						uint8(float64(gold.G())+strength*34), uint8(float64(gold.B())+strength*55))
					if err := canvas.DrawTextPixels(title[i:i+1], widget.Font(), shine,
						walk.Rectangle{X: start + prefix.Width, Y: textBounds.Y,
							Width: next.Width - prefix.Width + widget.IntFrom96DPI(5), Height: textBounds.Height},
						walk.TextVCenter|walk.TextSingleLine); err != nil {
						return err
					}
				}
			}
			accentY := bounds.Height - widget.IntFrom96DPI(5)
			accentWidth := min(measured.Width, widget.IntFrom96DPI(180))
			if err := fill(canvas, walk.Rectangle{X: (bounds.Width - accentWidth) / 2, Y: accentY,
				Width: accentWidth, Height: widget.IntFrom96DPI(1)}, brass); err != nil {
				return err
			}
			return nil
		},
	}
}

func fill(canvas *walk.Canvas, bounds walk.Rectangle, color walk.Color) error {
	if bounds.Width <= 0 || bounds.Height <= 0 {
		return nil
	}
	brush, err := walk.NewSolidColorBrush(color)
	if err != nil {
		return err
	}
	defer brush.Dispose()
	return canvas.FillRectanglePixels(brush, bounds)
}

// Keep the native text editor, including selection, clipboard and keyboard input.
func themePathField(edit *walk.LineEdit, shell *walk.Composite) {
	hwnd := edit.Handle()
	style := win.GetWindowLong(hwnd, win.GWL_STYLE)
	win.SetWindowLong(hwnd, win.GWL_STYLE, style&^win.WS_BORDER)
	extended := win.GetWindowLong(hwnd, win.GWL_EXSTYLE)
	win.SetWindowLong(hwnd, win.GWL_EXSTYLE, extended&^win.WS_EX_CLIENTEDGE)
	win.SetWindowPos(hwnd, 0, 0, 0, 0, 0,
		win.SWP_NOSIZE|win.SWP_NOMOVE|win.SWP_NOZORDER|win.SWP_NOACTIVATE|win.SWP_FRAMECHANGED)

	createRegion := windows.NewLazySystemDLL("gdi32.dll").NewProc("CreateRoundRectRgn")
	setRegion := windows.NewLazySystemDLL("user32.dll").NewProc("SetWindowRgn")
	update := func() {
		bounds := shell.BoundsPixels()
		if bounds.Width <= 0 || bounds.Height <= 0 {
			return
		}
		diameter := min(edit.IntFrom96DPI(12), bounds.Width, bounds.Height)
		margin := uintptr(edit.IntFrom96DPI(9))
		win.SendMessage(hwnd, win.EM_SETMARGINS, 3, margin|margin<<16)
		region, _, _ := createRegion.Call(0, 0, uintptr(bounds.Width), uintptr(bounds.Height), uintptr(diameter), uintptr(diameter))
		if region == 0 {
			return
		}
		if result, _, _ := setRegion.Call(uintptr(shell.Handle()), region, 1); result == 0 {
			win.DeleteObject(win.HGDIOBJ(region))
		}
	}
	shell.SizeChanged().Attach(update)
	update()
}

var (
	buttonSubclass         = windows.NewLazySystemDLL("comctl32.dll").NewProc("SetWindowSubclass")
	buttonDefault          = windows.NewLazySystemDLL("comctl32.dll").NewProc("DefSubclassProc")
	buttonLeaveHandlers    = make(map[uintptr]func())
	buttonSubclassCallback = syscall.NewCallback(func(hwnd, message, wParam, lParam, _, _ uintptr) uintptr {
		switch message {
		case win.WM_MOUSELEAVE, win.WM_CANCELMODE:
			if leave := buttonLeaveHandlers[hwnd]; leave != nil {
				leave()
			}
		case win.WM_NCDESTROY:
			delete(buttonLeaveHandlers, hwnd)
		}
		result, _, _ := buttonDefault.Call(hwnd, message, wParam, lParam)
		return result
	})
)

func lightenButton(color walk.Color) walk.Color {
	return walk.RGB(
		color.R()+(255-color.R())/5,
		color.G()+(255-color.G())/5,
		color.B()+(255-color.B())/5,
	)
}

func themedButton(slot **walk.CustomWidget, title string, primary bool, selected func() bool, click func()) CustomWidget {
	return themedButtonText(slot, title, func() string { return title }, primary, selected, click)
}

// Scale buttons and adjacent file and download actions use the same width.
func compactButton(slot **walk.CustomWidget, title string, selected func() bool, click func()) CustomWidget {
	button := themedButton(slot, title, false, selected, click)
	const width = 160
	button.MinSize.Width = width
	button.MaxSize.Width = width
	return button
}

// All launcher buttons share these dimensions, colors and focus/press states.
func themedButtonText(slot **walk.CustomWidget, title string, caption func() string, primary bool, selected func() bool, click func()) CustomWidget {
	return themedButtonWithFocus(slot, title, caption, primary, selected, click, cream)
}

func themedButtonWithFocus(slot **walk.CustomWidget, title string, caption func() string, primary bool, selected func() bool, click func(), focusBorder walk.Color) CustomWidget {
	return themedButtonControl(slot, title, caption, primary, selected, click, focusBorder, nil)
}

var paperIcon = [][]walk.Point{
	{{X: 4, Y: 1}, {X: 13, Y: 1}, {X: 18, Y: 6}, {X: 18, Y: 21}, {X: 4, Y: 21}, {X: 4, Y: 1}},
	{{X: 13, Y: 1}, {X: 13, Y: 6}, {X: 18, Y: 6}},
	{{X: 7, Y: 11}, {X: 15, Y: 11}}, {{X: 7, Y: 15}, {X: 15, Y: 15}},
}

var broomIcon = [][]walk.Point{
	{{X: 11, Y: 11}, {X: 20, Y: 2}},
	{{X: 4, Y: 12}, {X: 8, Y: 8}, {X: 14, Y: 14}, {X: 10, Y: 18}, {X: 2, Y: 20}, {X: 4, Y: 12}},
	{{X: 4, Y: 12}, {X: 10, Y: 18}}, {{X: 6, Y: 15}, {X: 3, Y: 19}},
}

type toolbarIconPaint func(*walk.Canvas, *walk.CustomWidget, walk.Rectangle, walk.Color) error

func themedIconButton(slot **walk.CustomWidget, title string, icon [][]walk.Point, click func()) CustomWidget {
	return themedToolbarButton(slot, title, click, func(canvas *walk.Canvas, widget *walk.CustomWidget, bounds walk.Rectangle, stroke walk.Color) error {
		return paintToolbarIcon(canvas, widget, bounds, icon, stroke)
	})
}

func themedFlagButton(slot **walk.CustomWidget, title string, flags *walk.Bitmap, click func()) CustomWidget {
	return themedToolbarButton(slot, title, click, func(canvas *walk.Canvas, widget *walk.CustomWidget, bounds walk.Rectangle, _ walk.Color) error {
		width, height := widget.IntFrom96DPI(27), widget.IntFrom96DPI(17)
		return canvas.DrawImageStretchedPixels(flags, walk.Rectangle{
			X: (bounds.Width - width) / 2, Y: (bounds.Height - height) / 2, Width: width, Height: height,
		})
	})
}

func themedToolbarButton(slot **walk.CustomWidget, title string, click func(), icon toolbarIconPaint) CustomWidget {
	button := themedButtonControl(slot, title, nil, false, nil, click, gold, icon)
	button.MinSize.Width, button.MaxSize.Width = themeButtonHeight, themeButtonHeight
	button.ToolTipText = title
	return button
}

func themedButtonControl(slot **walk.CustomWidget, title string, caption func() string, primary bool, selected func() bool, click func(), focusBorder walk.Color, icon toolbarIconPaint) CustomWidget {
	if slot == nil {
		slot = new(*walk.CustomWidget)
	}
	style := uint32(0)
	accessibility := Accessibility{Name: title, Role: AccRole(0x29)}
	if click != nil {
		style = 0x10000 // WS_TABSTOP
		accessibility = Accessibility{Name: title, Role: AccRole(0x2B), DefaultAction: tr("Pressionar")}
	}
	pressed, hovered := false, false
	return CustomWidget{
		AssignTo: slot, Accessibility: accessibility, Style: style,
		MinSize: Size{Width: 98, Height: themeButtonHeight}, MaxSize: Size{Height: themeButtonHeight}, StretchFactor: 1, PaintMode: PaintBuffered, InvalidatesOnResize: true,
		Font: themeFont(11, true),
		OnMouseMove: func(_, _ int, _ walk.MouseButton) {
			control := *slot
			if click == nil || hovered || !control.Enabled() {
				return
			}
			hwnd := uintptr(control.Handle())
			if _, bound := buttonLeaveHandlers[hwnd]; !bound {
				if result, _, _ := buttonSubclass.Call(hwnd, buttonSubclassCallback, 1, 0); result == 0 {
					return
				}
				buttonLeaveHandlers[hwnd] = func() {
					if hovered || pressed {
						hovered, pressed = false, false
						_ = control.Invalidate()
					}
				}
			}
			event := win.TRACKMOUSEEVENT{CbSize: uint32(unsafe.Sizeof(win.TRACKMOUSEEVENT{})), DwFlags: win.TME_LEAVE, HwndTrack: control.Handle()}
			if win.TrackMouseEvent(&event) {
				hovered = true
				_ = control.Invalidate()
			}
		},
		OnMouseDown: func(_, _ int, button walk.MouseButton) {
			if click != nil && button == walk.LeftButton && (*slot).Enabled() {
				pressed = true
				_ = (*slot).SetFocus()
				_ = (*slot).Invalidate()
			}
		},
		OnMouseUp: func(x, y int, button walk.MouseButton) {
			if button != walk.LeftButton {
				return
			}
			widget := *slot
			activate := pressed && widget.Enabled() && x >= 0 && y >= 0 && x < widget.ClientBoundsPixels().Width && y < widget.ClientBoundsPixels().Height
			pressed = false
			_ = widget.Invalidate()
			if activate {
				click()
			}
		},
		OnKeyUp: func(key walk.Key) {
			if click != nil && (*slot).Enabled() && (key == walk.KeySpace || key == walk.KeyReturn) {
				click()
			}
		},
		PaintPixels: func(canvas *walk.Canvas, _ walk.Rectangle) error {
			widget := *slot
			bounds := widget.ClientBoundsPixels()
			bg, fg, border := panel, cream, brass
			highlighted := primary || (selected != nil && selected())
			if highlighted {
				bg, fg, border = gold, plum, gold
			}
			if hovered && widget.Enabled() {
				bg = lightenButton(bg)
			}
			if pressed && widget.Enabled() {
				bg, fg = brass, plum
			}
			if !widget.Enabled() {
				bg, fg, border = field, muted, panel
			}
			if widget.Focused() && widget.Enabled() {
				border = focusBorder
			}
			if err := paintBackground(widget, canvas, bounds); err != nil {
				return err
			}
			if icon != nil {
				stroke, err := paintToolbarSurface(canvas, widget, bounds, hovered, pressed)
				if err != nil {
					return err
				}
				return icon(canvas, widget, bounds, stroke)
			}
			diameter := widget.IntFrom96DPI(16)
			if err := roundFill(canvas, bounds, border, diameter); err != nil {
				return err
			}
			inner := walk.Rectangle{X: 1, Y: 1, Width: bounds.Width - 2, Height: bounds.Height - 2}
			if err := roundFill(canvas, inner, bg, diameter-2); err != nil {
				return err
			}
			return drawButtonCaption(canvas, widget, caption(), fg, bounds)
		},
	}
}

func paintToolbarSurface(canvas *walk.Canvas, widget *walk.CustomWidget, bounds walk.Rectangle, hovered, pressed bool) (walk.Color, error) {
	px := widget.IntFrom96DPI
	stroke := walk.RGB(133, 82, 136)
	if widget.Enabled() && (hovered || pressed) {
		stroke = muted
		background := field
		if pressed {
			background = panel
		}
		if err := roundFill(canvas, bounds, background, px(12)); err != nil {
			return stroke, err
		}
	} else if !widget.Enabled() {
		stroke = panel
	}
	if widget.Enabled() && widget.Focused() && !hovered && !pressed {
		if err := fill(canvas, walk.Rectangle{X: bounds.Width/2 - px(5), Y: bounds.Height - px(3), Width: px(10), Height: px(2)}, stroke); err != nil {
			return stroke, err
		}
	}
	return stroke, nil
}

func paintToolbarIcon(canvas *walk.Canvas, widget *walk.CustomWidget, bounds walk.Rectangle, icon [][]walk.Point, stroke walk.Color) error {
	px := widget.IntFrom96DPI
	brush, err := walk.NewSolidColorBrush(stroke)
	if err != nil {
		return err
	}
	defer brush.Dispose()
	pen, err := walk.NewGeometricPen(walk.PenSolid, px(2), brush)
	if err != nil {
		return err
	}
	defer pen.Dispose()
	left, top := (bounds.Width-px(22))/2, (bounds.Height-px(22))/2
	for _, path := range icon {
		points := make([]walk.Point, len(path))
		for i, point := range path {
			points[i] = walk.Point{X: left + px(point.X), Y: top + px(point.Y)}
		}
		if err := canvas.DrawPolylinePixels(pen, points); err != nil {
			return err
		}
	}
	return nil
}

// The font glyph for □ has a small outline. Draw it at the capital-letter height.
func drawButtonCaption(canvas *walk.Canvas, widget *walk.CustomWidget, text string, color walk.Color, bounds walk.Rectangle) error {
	font := widget.Font()
	const centered = walk.TextCenter | walk.TextVCenter | walk.TextSingleLine | walk.TextEndEllipsis
	before, after, hasSquare := strings.Cut(text, "□")
	if !hasSquare {
		return canvas.DrawTextPixels(text, font, color, bounds, centered)
	}
	before = strings.TrimRight(before, " ")
	left, _, err := canvas.MeasureTextPixels(before, font, bounds, walk.TextSingleLine)
	if err != nil {
		return err
	}
	right, _, err := canvas.MeasureTextPixels(after, font, bounds, walk.TextSingleLine)
	if err != nil {
		return err
	}

	side := widget.IntFrom96DPI(10)
	gap := widget.IntFrom96DPI(3)
	width := left.Width + gap + side + gap + right.Width
	if width > bounds.Width {
		return canvas.DrawTextPixels(text, font, color, bounds, centered)
	}
	x := bounds.X + (bounds.Width-width)/2
	const aligned = walk.TextVCenter | walk.TextSingleLine
	if err := canvas.DrawTextPixels(before, font, color,
		walk.Rectangle{X: x, Y: bounds.Y, Width: left.Width + gap, Height: bounds.Height}, aligned); err != nil {
		return err
	}
	x += left.Width + gap
	y := bounds.Y + (bounds.Height-side)/2
	stroke := max(1, widget.IntFrom96DPI(1))
	for _, edge := range []walk.Rectangle{
		{X: x, Y: y, Width: side, Height: stroke},
		{X: x, Y: y + side - stroke, Width: side, Height: stroke},
		{X: x, Y: y, Width: stroke, Height: side},
		{X: x + side - stroke, Y: y, Width: stroke, Height: side},
	} {
		if err := fill(canvas, edge, color); err != nil {
			return err
		}
	}
	return canvas.DrawTextPixels(after, font, color,
		walk.Rectangle{X: x + side + gap, Y: bounds.Y, Width: right.Width + 1, Height: bounds.Height}, aligned)
}

const progressHeight = 28

func progressTrack(width, height, value int) *image.RGBA {
	result := image.NewRGBA(image.Rect(0, 0, width, height))
	filled := 1 + max(0, width-2)*min(100, max(0, value))/100
	coverage := func(x, y, inset float64) float64 {
		radius := float64(height)/2 - inset
		left, right := radius+inset, float64(width)-radius-inset
		if right < left {
			left, right = float64(width)/2, float64(width)/2
			radius = max(0, left-inset)
		}
		dx := x - max(left, min(x, right))
		dy := y - float64(height)/2
		return max(0, min(1, radius+0.5-math.Hypot(dx, dy)))
	}
	for y := range height {
		for x := range width {
			outer := coverage(float64(x)+0.5, float64(y)+0.5, 0)
			inner := coverage(float64(x)+0.5, float64(y)+0.5, 1)
			interior := field
			if x < filled {
				interior = gold
			}
			channel := func(background, border, fill byte) byte {
				return byte(float64(background)*(1-outer) + float64(border)*(outer-inner) + float64(fill)*inner + 0.5)
			}
			result.SetRGBA(x, y, color.RGBA{
				R: channel(plum.R(), brass.R(), interior.R()),
				G: channel(plum.G(), brass.G(), interior.G()),
				B: channel(plum.B(), brass.B(), interior.B()),
				A: 255,
			})
		}
	}
	return result
}

type goldProgress struct {
	widget *walk.CustomWidget
	value  int
}

func (p *goldProgress) SetValue(value int) {
	p.value = value
	if p.widget != nil {
		_ = p.widget.Invalidate()
	}
}

func (p *goldProgress) control() CustomWidget {
	return CustomWidget{
		AssignTo: &p.widget, Accessibility: Accessibility{Name: tr("Progresso da compilação"), Role: AccRole(0x30)},
		Font: themeFont(10, true), MinSize: Size{Height: progressHeight}, MaxSize: Size{Height: progressHeight}, PaintMode: PaintBuffered, InvalidatesOnResize: true,
		PaintPixels: func(canvas *walk.Canvas, _ walk.Rectangle) error {
			bounds := p.widget.ClientBoundsPixels()
			if bounds.Width <= 0 || bounds.Height <= 0 {
				return nil
			}
			track, err := walk.NewBitmapFromImageForDPI(progressTrack(bounds.Width, bounds.Height, p.value), p.widget.DPI())
			if err != nil {
				return err
			}
			defer track.Dispose()
			if err := canvas.DrawImageStretchedPixels(track, bounds); err != nil {
				return err
			}
			color := cream
			if p.value >= 56 {
				color = plum
			}
			return canvas.DrawTextPixels(fmt.Sprintf("%d%%", p.value), p.widget.Font(), color, bounds, walk.TextCenter|walk.TextVCenter|walk.TextSingleLine)
		},
	}
}
