//////////////////////////////////////////////////////////////////////////////////
// Copyright (C) Inspiration Byte
// 2009-2020
//////////////////////////////////////////////////////////////////////////////////
// Description: EGUI control base
//////////////////////////////////////////////////////////////////////////////////

#pragma once
#include "equi_defs.h"
#include "font/IFont.h"

#ifdef GetParent
#undef GetParent
#endif //GetParent

class CMeshBuilder;
class IGPURenderPassRecorder;
struct KVSection;
struct FontStyleParam;

#define UICMD_ARGV(index)		event.args[index]
#define UICMD_ARGC				event.args.numElem()

// a helper macro for baseclass defintion
#define EQUI_CLASS( className, baseClassName )					\
	using ThisClass = className;								\
	using BaseClass = baseClassName;							\
	virtual const char*	GetClassname() const override { return ThisClass::Classname(); }		\
	static const char* Classname() { return #className; }		\

namespace equi
{
static constexpr int MAX_CONTROL_DEPTH = 48;

struct EvtHandler;
class IUIControl;
using EvtCallback = EqFunction<int(IUIControl*, const EvtHandler&, void*)>;

struct EvtHandler
{
	EvtCallback		callback;
	Array<EqString>	args{ PP_SL };
	EqString		name;
	int				uid{ 0 };
};

using TransformStack = FixedArray<maMat4, MAX_CONTROL_DEPTH>;

struct RenderContextAbstract
{
	RenderContextAbstract(IGPURenderPassRecorder* recorder, TransformStack& transformStack)
		: rendPassRecorder(recorder)
		, transformStack(transformStack)
	{
	}
	
	TransformStack&			transformStack;
	IGPURenderPassRecorder* rendPassRecorder{ nullptr };
};

struct ControlRenderContext : public RenderContextAbstract
{
	ControlRenderContext(IGPURenderPassRecorder* recorder)
		: RenderContextAbstract(recorder, transformStackStorage)
	{
		transformStack.append(identity4);
	}

	TransformStack transformStackStorage;
};

// Adds a convex polygon to PRIM_TRIANGLE_STRIP mesh of DrawSelf. The edges that are slanted on the screen
// (by the points or the control transform) fade out in one pixel, the material must blend by the vertex color alpha.
// The points go around the polygon. The fading edges need CULL_NONE.
void MeshAddSmoothPolygon(CMeshBuilder& meshBuilder, ArrayCRef<maVec2> points, ArrayCRef<maVec2> texCoords, const ColorRGBA& color);

// same for a rectangle
void MeshAddSmoothRectangle(CMeshBuilder& meshBuilder, const maRect& rect, const maRect& uvRect, const ColorRGBA& color);

template <class T>
inline T* DynamicCast(IUIControl* control);

//-------------------------------------------------------------
// EqUI control interface
// use equi::DynamicCast to convert type
//-------------------------------------------------------------
class IUIControl : public WeakRefObject<IUIControl>
{
	friend class CUIManager;
public:
	IUIControl();
	virtual ~IUIControl();

	template<typename T>
	const T*					As() const {return equi::DynamicCast<T>(this); }

	template<typename T>
	T*							As() { return equi::DynamicCast<T>(this); }

	virtual void				InitFromKeyValues(const KVSection& sec, bool keepElements = false);

	virtual void				Parse(const KVSection& sec);

	// name and type
	const char*					GetName() const						{return m_name.ToCString();}
	void						SetName(const char* pszName)		{m_name = pszName;}

	// label (UTF-8)
	const char*					GetLabel() const;
	void						SetLabel(const char* pszLabel);

	const wchar_t*				GetLabelText() const;
	void						SetLabelText(const wchar_t* pszLabel);

	// visibility
	virtual void				Show()								{m_visible = true;}
	virtual void				Hide()								{m_visible = false;}

	virtual void				SetVisible(bool bVisible)			{bVisible ? Show() : Hide();}
	virtual bool				IsVisible() const;

	virtual void				SetSelfVisible(bool bVisible)		{m_selfVisible = bVisible;}
	virtual bool				IsSelfVisible() const				{return m_selfVisible;}

	virtual void				SetClipsChilds(bool bEnable)		{ m_clipChilds = bEnable; }
	virtual bool				IsClipsChilds() const				{return m_clipChilds;}

	virtual void				SetClipTransform(bool bEnable)		{ m_clipTransform = bEnable; }
	virtual bool				HasClipTransform() const			{return m_clipTransform;}

	// activation
	virtual void				Enable(bool value)					{m_enabled = value;}
	virtual bool				IsEnabled() const;

	// position and size
	void						SetSize(const maIntVec2& size);
	void						SetPosition(const maIntVec2& pos);

	const maIntVec2&			GetSize() const;
	const maIntVec2&			GetPosition() const;

	void						SetAnchors(int anchor)				{ m_anchors = anchor; }
	int							GetAnchors() const					{ return m_anchors; }

	void						SetAlignment(int alignmentFlags)	{ m_alignment = alignmentFlags; }
	int							GetAlignment() const				{ return m_alignment; }

	void						SetScaling(int scalingMode)			{ m_scaling = scalingMode; }
	int							GetScaling() const					{ return m_scaling; }

	// real rectangle, size position
	void						SetRectangle(const maIntRect& rect);
	virtual maIntRect		GetRectangle() const;

	// sets new transformation. Set all zeros to reset
	// NOTE: does not touch skew, so code animating translate/scale/rotate keeps a skew set in the layout
	void						SetTransform(const maVec2& translate, const maVec2& scale, float rotate);

	// skew (shear) in degrees, applied around the control's centre before rotation and scale.
	// x > 0: top edge leans right ("/"), the vertical sides tilt. y > 0: right edge rises, the horizontal sides tilt.
	// Clamped to +/-80 degrees.
	void						SetSkew(const maVec2& skewDegrees);
	maVec2					GetSkew() const;

	// drawn rectangle
	virtual maIntRect		GetClientRectangle() const;

	// returns the scaling of element
	maVec2					CalcScaling() const;

	const maVec2&				GetSizeDiff() const;
	const maVec2&				GetSizeDiffPerc() const;

	// child controls
	void						AddChild(IUIControl* pControl);
	void						RemoveChild(IUIControl* pControl, bool destroy = true);
	IUIControl*					FindChild( const char* pszName );
	IUIControl*					FindChildRecursive( const char* pszName );
	IUIControl*					Get( const char* pathToElem);
	void						ClearChilds( bool destroy = true );
	void						ClearAll( bool destroyChilds = true );
	void						ForEachChild(const EqFunction<bool(IUIControl* child)>& childFunc);

	IUIControl*					GetParent() const						{ return m_parent; }
	List<IUIControl*>::Iterator	GetFirstChild() const					{ return m_childs.first(); }
	List<IUIControl*>::Iterator	GetLastChild() const					{ return m_childs.last(); }

	virtual IEqFont*			GetFont() const;

	virtual void				SetFontScale(const maVec2& scale)		{ m_font.fontScale = scale; }
	virtual const maVec2&		GetFontScale() const					{ return m_font.fontScale; }

	// text properties
	const ColorRGBA&			GetTextColor() const					{ return m_font.textColor; }
	void						SetTextColor(const ColorRGBA& color)	{ m_font.textColor = color; }

	void						SetTextAlignment(int alignmentFlags)	{ m_font.textAlignment = alignmentFlags; }
	int							GetTextAlignment() const				{ return m_font.textAlignment; }

	// 0, TEXT_STYLE_UPPERCASE or TEXT_STYLE_LOWERCASE
	void						SetTextCase(int styleFlag)				{ m_font.textCase = styleFlag & (TEXT_STYLE_UPPERCASE | TEXT_STYLE_LOWERCASE); }
	int							GetTextCase() const						{ return m_font.textCase; }

	virtual	void				GetCalcFontStyle(FontStyleParam& style) const;

	// PURE VIRTUAL
	virtual const char*			GetClassname() const = 0;

	// rendering
	virtual void				Render(int depth, RenderContextAbstract& context);

	virtual IUIControl*			HitTest(const maIntVec2& point) const;

	// Events
	int							AddEventHandler(const char* pszName, EvtCallback&& cb);
	void						RemoveEventHandler(int handlerId);
	void						RemoveEventHandlers(const char* name);

	int							RaiseEvent(const char* name, void* userData);
	int							RaiseEventUid(int uid, void* userData);

	virtual maIntRect		GetClientScissorRectangle(int depth, const RenderContextAbstract& context) const;
	static maIntRect			TransformScissorRectangle(const maIntRect& rect, const maMat4& transform);
	static maIntRect			ClipScissorRectangle(const maIntRect& rect, const maIntRect& parentRect);

protected:
	struct Transform
	{
		float		rotation{ 0.0f };
		maVec2	translation{ 0.0f };
		maVec2	scale{ 1.0f };
		maVec2	skew{ 0.0f };	// degrees
	};

	struct FontProps
	{
		IEqFont*	font{ nullptr };
		maVec2	fontScale{ 1 };
		ColorRGBA	textColor{ 1.0f };
		float		textWeight{ 0.0f };
		int			textAlignment{ TEXT_ALIGN_LEFT | TEXT_ALIGN_TOP };
		int			textCase{ 0 };		// 0, TEXT_STYLE_UPPERCASE or TEXT_STYLE_LOWERCASE

		ColorRGBA	shadowColor{ 0.0f, 0.0f, 0.0f, 0.7f };
		float		shadowOffset{ 1.0f };
		float		shadowWeight{ 0.01f };

		bool		monoSpace{ false };
	};

	using FontCollection = Map<uint, FontProps>;

	const FontProps*			FindFont(const char* name, const char* requestedBy) const;

	// rendering
	virtual void				RenderChilds(int depth, RenderContextAbstract& context);

	void						InitFonts(const KVSection& sec);
	void						InitChildItems(const KVSection& sec, bool keepElements = false);

	void						ResetSizeDiffs();
	virtual void				DrawSelf(const maIntRect& rect, IGPURenderPassRecorder* rendPassRecorder) = 0;

	static int					CommandCb(IUIControl* control, const EvtHandler& event, void* userData);

	// events
	virtual bool				ProcessMouseEvents(const maIntVec2& mousePos, const maIntVec2& mouseDelta, int nMouseButtons, int flags) { return true; }
	virtual bool				ProcessKeyboardEvents(int nKeyButtons, int flags) { return true; }

	IUIControl*					m_parent{ nullptr };
	List<IUIControl*>			m_childs{ PP_SL };		// child panels
	Array<EvtHandler>			m_eventCallbacks{ PP_SL };	// DEPRECATED, not used - might be removed or reworked
	FontCollection				m_fontCollection{ PP_SL };
	FontProps					m_font;

	Transform					m_transform;

	maIntVec2					m_position{ 0 };
	maIntVec2					m_size{ 64 };
	maIntVec2					m_sizeReal{ 64 };
	// for anchors
	maVec2					m_sizeDiff{ 0.0f };
	maVec2					m_sizeDiffPerc{ 1.0f };

	EqString					m_name;
	EqString					m_label;
	EqWString					m_labelTextValue;
	EqWStringRef				m_labelText;

	int							m_alignment { UI_ALIGN_LEFT | UI_ALIGN_TOP };
	int							m_anchors { 0 };
	int							m_scaling { UI_SCALING_NONE };

	bool						m_visible{ true };
	bool						m_selfVisible{ true };
	bool						m_enabled{ true };
	bool						m_clipChilds{ true };
	bool						m_clipTransform{ true };
};

template <class T> 
inline T* DynamicCast(IUIControl* control)
{
	if(control == nullptr)
		return nullptr;

	if(!CString::Compare(T::Classname(), control->GetClassname())) 
		return (T*)control;

	return nullptr;
}

};