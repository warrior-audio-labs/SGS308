#pragma once
#include <algorithm>
#include <cmath>

// Rack-free envelope follower + transient detector for SGS 308
// (design §§7-8). Input target is the rectified, sensitivity-scaled
// follower signal (may exceed 10 V pre-clamp for overload detection).

struct EnvelopeTracker {
	float env = 0.f;
	float floorEnv = 0.f;
	float lockout = 0.f;

	void reset() {
		env = 0.f;
		floorEnv = 0.f;
		lockout = 0.f;
	}

	// Fast attack (instant to target), exponential decay toward
	// target with time constant decaySec. Returns env state.
	float processEnv(float dt, float target, float decaySec) {
		if (!std::isfinite(dt) || dt < 0.f)
			dt = 0.f;
		if (!std::isfinite(target))
			target = 0.f;
		if (!(decaySec > 0.f))
			decaySec = 0.5f;
		if (target > env) {
			env = target;
		} else {
			float coeff = 1.f - std::exp(-dt / decaySec);
			env += coeff * (target - env);
		}
		if (env < floorEnv) {
			floorEnv = env;
		} else {
			float coeff = 1.f - std::exp(-dt / decaySec);
			floorEnv += coeff * (env - floorEnv);
		}
		if (lockout > 0.f)
			lockout -= dt;
		return env;
	}

	bool sustainedGate() const { return env >= 5.f; }

	// Transient onset: env at least 2 V above its trailing floor
	// with the lockout expired. Caller triggers a 1 ms pulse.
	bool transientTrigger(float decaySec) {
		if (env - floorEnv >= 2.f && lockout <= 0.f) {
			lockout = decaySec;
			return true;
		}
		return false;
	}
};
