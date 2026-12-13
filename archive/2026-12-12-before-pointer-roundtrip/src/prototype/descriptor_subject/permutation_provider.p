list_type := \a_type:@=>@{ nil:*; cons:a_type->*->*; };
permutation := \a_type:@=>@\left:list_type a_type=>@\right:list_type a_type=>{
	nil:* (list_type a_type).nil (list_type a_type).nil;
	keep:(head:a_type)->(xs:list_type a_type)->(ys:list_type a_type)->* xs ys->
		* ((list_type a_type).cons head xs) ((list_type a_type).cons head ys);
	swap:(x:a_type)->(y:a_type)->(xs:list_type a_type)->
		* ((list_type a_type).cons x ((list_type a_type).cons y xs))
			((list_type a_type).cons y ((list_type a_type).cons x xs));
	compose:(xs:list_type a_type)->(ys:list_type a_type)->(zs:list_type a_type)->
		* xs ys->* ys zs->* xs zs;
};
