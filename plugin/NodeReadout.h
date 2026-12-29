// The field owns the voice and gesture. Plugkit paints the value card and
// supplies the actual editor, including Return, Escape and focus loss.
struct NodeReadout
{
    enum class Part
    {
        pan,
        level,
        delay
    };
    float node;
    Part part;
    String title, value;
    Rectangle<int> bounds;
    Rectangle<int> editorBounds () const
    {
        namespace card = staple::readoutCard;
        return bounds.withTrimmedTop (card::paddingTop + card::titleLine)
            .withTrimmedBottom (card::paddingBottom)
            .reduced (layout::menuPadding, 0);
    }
    void draw (Graphics &g, Component &owner, bool typing, bool rejected) const
    {
        const auto hint = part == Part::pan ? "Use L or R" : part == Part::level ? "Enter dB" : "Use ms or s";
        staple::drawReadoutCard (g, bounds.toFloat (), rejected ? String (hint) : title, typing ? String () : value, false,
                                 &owner);
    }
};
