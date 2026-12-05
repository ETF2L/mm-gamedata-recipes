// Copyright 2026 ETF2L Contributors, davenonymous
//
// The binary the overrides test computes a value from: a shared library
// whose vtable _ZTV9Exhibited holds _ZN9Exhibited6secondEv at index 1.

struct Exhibited {
	virtual int first();
	virtual int second();
};

int Exhibited::first() {
	return 1;
}

int Exhibited::second() {
	return 2;
}
