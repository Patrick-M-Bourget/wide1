#include "WideEditor.h"

AudioProcessor *JUCE_CALLTYPE createPluginFilter ()
{
    return new WideProcessor ();
}
