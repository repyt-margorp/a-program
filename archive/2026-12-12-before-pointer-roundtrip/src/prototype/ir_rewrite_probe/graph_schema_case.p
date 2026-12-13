// Descriptive graph schema probe; automatic @f generation is still absent.
Bool := @{false:*;true:*;};
f := \x:Bool => x;
Graph := @\input:Bool => @\output:Bool => {
	case0:(x:Bool)->* x x;
};
graph_of_f := \x:Bool => Graph.case0 x;
graph_of_f :: (x:Bool)->Graph x (f x);
