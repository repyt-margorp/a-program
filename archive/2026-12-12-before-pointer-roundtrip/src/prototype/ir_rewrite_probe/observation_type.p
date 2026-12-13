// Diagnostic: a materialized observed case used again as a dependent type.
Bool := @{ false:*; true:*; };
ty := \d:Bool => #EXTRACT (d @false => #RETURN Bool @true => #RETURN Bool);
id := \d:Bool => \x:ty d => x;
id :: (d:Bool)->ty d->ty d;
