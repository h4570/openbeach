#pragma once

#include "game/ui/gui_image_list.h"

namespace obl::gui_image_list {

template<class Env>
List* Construct(List& list, int x0, int y0, int x1, int y1, const char* name, const char* highlight, int spacingX, int spacingY, Env& env)
{
    list.m_spacingX = spacingX;
    list.m_spacingY = spacingY;
    list.m_refreshTimer = 0;
    list.m_refresh = 1;
    list.m_entriesBegin = list.m_entriesEnd = list.m_entriesCap = nullptr;
    list.m_imagesBegin = list.m_imagesEnd = list.m_imagesCap = nullptr;
    list.m_labelsBegin = list.m_labelsEnd = list.m_labelsCap = nullptr;
    for (int kind = 0; kind < 10; ++kind) {
        if (std::strcmp(name, env.KindName(kind)) == 0) {
            list.m_kind = kind;
            break;
        }
    }

    void* memory = env.template NewRecord<ui::GuiImageData>();
    list.m_highlight = memory ? env.ConstructImage(memory, x0, y0, x1, y1, highlight) : nullptr;
    list.m_type = 0x11;
    return &list;
}

template<class Env> void ClearEntries(List& list, Env& env)
{
    auto* const end = list.m_entriesEnd;
    for (auto* p = list.m_entriesBegin; p != end; ++p)
        if (*p) env.DeleteEntry(**p);
}

template<class Env> void ClearLabels(List& list, Env& env)
{
    auto* const end = list.m_labelsEnd;
    for (auto* p = list.m_labelsBegin; p != end; ++p)
        if (*p) env.Free(*p);
}

template<class Env> void Destruct(List& list, Env& env)
{
    ClearEntries(list, env);
    list.m_entriesEnd = list.m_entriesBegin;
    ClearLabels(list, env);
    list.m_labelsEnd = list.m_labelsBegin;
    ClearImages(list, env);
    if (list.m_highlight) env.DeleteWidget(*static_cast<Widget*>(list.m_highlight));
    if (list.m_labelsBegin) env.ReleaseStorage(list.m_labelsBegin, list.m_labelsCap);
    if (list.m_imagesBegin) env.ReleaseStorage(list.m_imagesBegin, list.m_imagesCap);
    if (list.m_entriesBegin) env.ReleaseStorage(list.m_entriesBegin, list.m_entriesCap);
}

template<class Env> void SetPaletteMode(List& list, Env& env)
{
    if (list.m_kind == 4)
        env.SetMode(env.PickedScenery()->m_PathFlag == 0 ? kModePath : kModeGrass);
    else if (list.m_kind == 3 || (list.m_kind >= 5 && list.m_kind <= 9))
        env.SetMode(kModeScenery);
}

template<class Env> void SetPaletteContext(List& list, int selected, Env& env)
{
    if (list.m_kind >= 0 && list.m_kind <= 9)
        env.SetContext(list.m_kind <= 2 ? kBuildingContext : kSceneryContext, list.m_entriesBegin[selected]->m_id);
}

template<class Env> void SyncScrollTop(List& list, Env& env)
{
    if (list.m_scrollTop == list.m_scroll->m_top) return;
    const uint32_t first = VisibleBegin(list), end = VisibleEnd(list);
    for (uint32_t i = first; i < end; ++i) env.ResetTooltip(*list.m_imagesBegin[i]);
    list.m_scrollTop = list.m_scroll->m_top;
    PlaceVisibleRows(list, env);
    env.InvalidateDialogs();
}

template<class Env> bool OnMouseWheel(List& list, int x, int y, int delta, Env& env)
{
    if (!list.m_scroll || !env.HitTest(list, x, y)) return false;
    const bool handled = env.OnMouseWheel(*list.m_scroll, x, y, delta);
    SyncScrollTop(list, env);
    return handled;
}

template<class Env> void Update(List& list, float dt, Env& env)
{
    if (env.Mode() == 10 && list.m_imagesBegin != list.m_imagesEnd) {
        list.m_selected = -1;
        env.InvalidateDialogs();
    }
    if (list.m_refresh) {
        const double elapsed = static_cast<double>(dt) + list.m_refreshTimer;
        list.m_refreshTimer = static_cast<float>(elapsed);
        if (elapsed >= 2.0) {
            const uint32_t previousCount = Count(list.m_entriesBegin, list.m_entriesEnd);
            const int selectedId = list.m_selected >= 0 && static_cast<uint32_t>(list.m_selected) < previousCount
                    ? list.m_entriesBegin[list.m_selected]->m_id
                    : -1;
            ClearEntries(list, env);
            list.m_entriesEnd = list.m_entriesBegin;
            ClearLabels(list, env);
            list.m_labelsEnd = list.m_labelsBegin;
            list.m_refreshTimer = 0;
            env.Populate(list);
            const uint32_t count = Count(list.m_entriesBegin, list.m_entriesEnd);
            if (selectedId != -1 && count != previousCount) {
                list.m_selected = -1;
                for (uint32_t i = 0; i < count; ++i) {
                    if (list.m_entriesBegin[i]->m_id != selectedId) continue;
                    list.m_selected = static_cast<int>(i);
                    break;
                }
            }
            env.Refresh(list);
            env.Invalidate(list);
            SetPaletteMode(list, env);
        }
    }
    if (list.m_scroll) {
        env.UpdateImage(*list.m_scroll, dt);
        SyncScrollTop(list, env);
    }
    for (auto* p = list.m_imagesBegin; p != list.m_imagesEnd; ++p) env.UpdateImage(**p, dt);
}

template<class Env> uint8_t OnMouseLeft(List& list, int x, int y, int state, Env& env)
{
    env.TrackTooltip(list, x, y, state);
    if (list.m_scroll) {
        const bool handled = env.OnMouseLeft(*list.m_scroll, x, y, state);
        SyncScrollTop(list, env);
        if (handled) return 1;
    }
    int selected = -1;
    const uint32_t end = VisibleEnd(list);
    for (uint32_t i = VisibleBegin(list); i < end; ++i) {
        Widget& icon = *list.m_imagesBegin[i];
        env.OnMouseLeft(icon, x, y, state);
        if (env.IsClicked(icon)) {
            icon.m_clicked = 0;
            selected = static_cast<int>(i);
            break;
        }
    }
    const bool clicked = selected != -1;
    if (clicked && selected != list.m_selected) {
        env.ClickSound();
        if (list.m_imagesBegin != list.m_imagesEnd) {
            list.m_selected = selected;
            if (selected == -1)
                env.InvalidateDialogs();
            else
                SetPaletteContext(list, selected, env);
        }
        SetPaletteMode(list, env);
    }
    return clicked;
}

template<class Env> void Draw(List& list, Env& env)
{
    if (!list.m_dirty) return;
    const uint32_t first = VisibleBegin(list), end = VisibleEnd(list);
    for (uint32_t i = first; i < end; ++i) env.Draw(*list.m_imagesBegin[i]);
    if (list.m_selected >= static_cast<int32_t>(first) && list.m_selected < static_cast<int32_t>(end)) {
        int rect[4];
        const int* bounds = env.Bounds(*list.m_imagesBegin[list.m_selected], rect);
        auto& highlight = *static_cast<Widget*>(list.m_highlight);
        env.SetPosition(highlight, Sub(bounds[0], 2), Sub(bounds[1], 2));
        env.Draw(highlight);
    }
    if (list.m_scroll) {
        auto* label = list.m_labelsBegin;
        for (uint32_t i = 0; i < end; ++i) {
            if (!list.m_entriesBegin[i]->m_hasCount) continue;
            if (i >= first) env.DrawLabel(**label);
            ++label;
        }
        env.Draw(*list.m_scroll);
        env.DrawOverlay(*list.m_scroll);
    } else {
        for (auto* p = list.m_labelsBegin; p != list.m_labelsEnd; ++p) env.DrawLabel(**p);
    }
    list.m_dirty = 0;
}

template<class Env> void Invalidate(List& list, Env& env)
{
    env.BaseInvalidate(list);
    if (list.m_scroll) env.Invalidate(*list.m_scroll);
    auto* const end = list.m_imagesEnd;
    for (auto* p = list.m_imagesBegin; p != end; ++p) env.Invalidate(**p);
    env.Invalidate(*static_cast<Widget*>(list.m_highlight));
}

template<class Env> void Translate(List& list, int dx, int dy, Env& env)
{
    env.BaseTranslate(list, dx, dy);
    if (list.m_scroll) env.Translate(*list.m_scroll, dx, dy);
    for (auto* p = list.m_imagesBegin; p != list.m_imagesEnd; ++p) env.Translate(**p, dx, dy);
    for (auto* p = list.m_labelsBegin; p != list.m_labelsEnd; ++p) {
        (*p)->m_x = Add((*p)->m_x, dx);
        (*p)->m_y = Add((*p)->m_y, dy);
    }
}

template<class Env> void SetVisible(List& list, uint32_t visible, Env& env)
{
    env.BaseSetVisible(list, visible);
    if (!list.m_visible) {
        ClearEntries(list, env);
        list.m_entriesEnd = list.m_entriesBegin;
        ClearLabels(list, env);
        list.m_labelsEnd = list.m_labelsBegin;
        ClearImages(list, env);
        list.m_imagesCreated = false;
        list.m_scrollTop = 0;
        return;
    }
    list.m_refresh = 1;
    env.UpdateList(list, 2.0f);
    if (!list.m_imagesCreated) env.CreateImages(list);
    if (list.m_imagesBegin != list.m_imagesEnd) {
        list.m_selected = 0;
        SetPaletteContext(list, 0, env);
    }
    SetPaletteMode(list, env);
}

} // namespace obl::gui_image_list
