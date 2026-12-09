// Layered Blueprint graph layout, ported from the Meatload plugin; exec runs left to right, pure inputs sit in the column before their consumer

#pragma once

#include "CoreMinimal.h"

class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;

namespace MCPGraphLayout
{
	// Lays out every non-comment node of Graph around its current top-left; returns the reroute knots it added
	TArray<UEdGraphNode*> LayoutGraph(UEdGraph* Graph, bool bAddKnots);

	// Estimated size; slate measurement is not available outside an open editor
	FIntPoint EstimateNodeSize(const UEdGraphNode* Node);

	// Estimated distance from the top of a pin's node to the pin's centre
	int32 EstimatePinOffset(const UEdGraphPin* Pin);

	// Where a reroute knot's wire attaches, relative to the knot's position
	FIntPoint GetKnotPinOffset();
}
