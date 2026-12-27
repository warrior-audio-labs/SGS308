#include "plugin.hpp"
#include "EnvelopeTracker.hpp"
#include <array>
#include <cmath>

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float sanitizef(float v) { return std::isfinite(v) ? v : 0.f; }

struct SGS308 : Module {
	enum ParamId {
		CH1_GAIN, CH1_SENS, CH1_DECAY, CH1_RESPONSE,
		CH2_GAIN, CH2_SENS, CH2_DECAY, CH2_RESPONSE,
		CH3_GAIN, CH3_SENS, CH3_DECAY, CH3_RESPONSE,
		PARAMS_LEN
	};
	enum InputId {
		CH1_AUDIO, CH1_FOLLOWER,
		CH2_AUDIO, CH2_FOLLOWER,
		CH3_AUDIO, CH3_FOLLOWER,
		EXPAND_IN,
		INPUTS_LEN
	};
	enum OutputId {
		CH1_PREAMP, CH1_ENV1, CH1_ENV2, CH1_PULSE,
		CH2_PREAMP, CH2_ENV1, CH2_ENV2, CH2_PULSE,
		CH3_PREAMP, CH3_ENV1, CH3_ENV2, CH3_PULSE,
		MIXED_PREAMP,
		OUTPUTS_LEN
	};
	enum LightId { LIGHTS_LEN };

	std::array<EnvelopeTracker, 3> trackers;
	std::array<dsp::PulseGenerator, 3> pulseGens;
	bool overload[3] = {false, false, false};

	static int gainParam(int ch) { return ch * 4 + 0; }
	static int sensParam(int ch) { return ch * 4 + 1; }
	static int decayParam(int ch) { return ch * 4 + 2; }
	static int respParam(int ch) { return ch * 4 + 3; }
	static int audioInput(int ch) { return ch * 2 + 0; }
	static int followerInput(int ch) { return ch * 2 + 1; }

	struct DecayQuantity : ParamQuantity {
		float baseSec() {
			float v = clampf(sanitizef(getValue()), 0.f, 1.f);
			return 0.001f * std::pow(5000.f, v);
		}
		std::string getDisplayValueString() override {
			float t = baseSec();
			if (t < 1.f)
				return string::f("%.3g ms", (double)(t * 1000.f));
			return string::f("%.3g s", (double)t);
		}
		float getDisplayValue() override { return baseSec(); }
		void setDisplayValue(float sec) override {
			float s = clampf(sanitizef(sec), 0.001f, 5.f);
			setValue(clampf(std::log(s / 0.001f) / std::log(5000.f), 0.f, 1.f));
		}
	};

	std::string getStatusText() {
		std::string s;
		for (int ch = 0; ch < 3; ch++) {
			if (ch > 0)
				s += ", ";
			s += string::f("Channel %d %s", ch + 1, overload[ch] ? "overload" : "normal");
		}
		return s;
	}

	SGS308() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int ch = 0; ch < 3; ch++) {
			std::string p = string::f("Channel %d", ch + 1);
			configParam(gainParam(ch), -20.f, 60.f, 0.f, p + " gain", " dB");
			configParam(sensParam(ch), -40.f, 40.f, 0.f, p + " sensitivity", " dB");
			configParam<DecayQuantity>(decayParam(ch), 0.f, 1.f, 0.729f, p + " decay time");
			configSwitch(respParam(ch), 0.f, 1.f, 0.f, p + " pulse response", {"Sustained", "Transient"});
			paramQuantities[respParam(ch)]->randomizeEnabled = false;

			configInput(audioInput(ch), p + " audio input");
			configOutput(ch * 4 + 0, p + " preamp output");
			configInput(followerInput(ch), string::f("%s follower audio input, normalled to %s preamp output", p.c_str(), p.c_str()));
			configOutput(ch * 4 + 1, p + " envelope CV output 1");
			configOutput(ch * 4 + 2, p + " envelope CV output 2");
			configOutput(ch * 4 + 3, p + " pulse output");
		}
		configInput(EXPAND_IN, "Expand input");
		configOutput(MIXED_PREAMP, "Mixed preamplifier output");
	}

	void onReset(const Module::ResetEvent& e) override {
		Module::onReset(e);
		for (int ch = 0; ch < 3; ch++) {
			trackers[ch].reset();
			pulseGens[ch].reset();
			overload[ch] = false;
		}
	}

	void process(const ProcessArgs& args) override {
		float dt = sanitizef(args.sampleTime);
		if (dt < 0.f)
			dt = 0.f;
		float mixSum = 0.f;
		for (int ch = 0; ch < 3; ch++) {
			float gainDb = clampf(sanitizef(params[gainParam(ch)].getValue()), -20.f, 60.f);
			float gainAmp = std::pow(10.f, gainDb / 20.f);
			float audio = clampf(sanitizef(inputs[audioInput(ch)].getVoltage()), -10.f, 10.f);
			float preamp = clampf(audio * gainAmp, -10.f, 10.f);
			outputs[ch * 4 + 0].setVoltage(preamp);
			mixSum += preamp;

			float followerIn = inputs[followerInput(ch)].isConnected()
				? clampf(sanitizef(inputs[followerInput(ch)].getVoltage()), -10.f, 10.f)
				: preamp;
			float sensDb = clampf(sanitizef(params[sensParam(ch)].getValue()), -40.f, 40.f);
			float sensAmp = std::pow(10.f, sensDb / 20.f);
			float target = std::fabs(followerIn) * sensAmp;
			float v = clampf(sanitizef(params[decayParam(ch)].getValue()), 0.f, 1.f);
			float decaySec = 0.001f * std::pow(5000.f, v);
			float env = trackers[ch].processEnv(dt, target, decaySec);
			overload[ch] = env > 10.f;
			float envOut = clampf(env, 0.f, 10.f);
			outputs[ch * 4 + 1].setVoltage(envOut);
			outputs[ch * 4 + 2].setVoltage(envOut);

			bool transientMode = sanitizef(params[respParam(ch)].getValue()) > 0.5f;
			if (transientMode) {
				if (trackers[ch].transientTrigger(decaySec))
					pulseGens[ch].trigger(0.001f);
				outputs[ch * 4 + 3].setVoltage(pulseGens[ch].process(dt) ? 10.f : 0.f);
			} else {
				outputs[ch * 4 + 3].setVoltage(trackers[ch].sustainedGate() ? 10.f : 0.f);
			}
		}
		float expand = inputs[EXPAND_IN].isConnected() ? clampf(sanitizef(inputs[EXPAND_IN].getVoltage()), -10.f, 10.f) : 0.f;
		outputs[MIXED_PREAMP].setVoltage(clampf(mixSum + expand, -10.f, 10.f));
	}
};

struct ReadOnlyTextField308 : ui::TextField {
	std::string lockedText;
	void setLockedText(const std::string& s) {
		if (lockedText == s)
			return;
		lockedText = s;
		setText(s);
	}
	void step() override {
		if (text != lockedText)
			setText(lockedText);
		ui::TextField::step();
	}
	void onSelectText(const SelectTextEvent& e) override { (void)e; }

	// Read-only status display: never become Rack's selected widget, because
	// while a ui::TextField is selected RackAccess disables its keyboard
	// commands, including Command+Enter for the module menu.
	void onButton(const ButtonEvent& e) override {
		if (e.button == GLFW_MOUSE_BUTTON_LEFT) {
			// Consuming with a NULL target makes EventState clear selectedWidget.
			e.consume(NULL);
			return;
		}
		if (e.button == GLFW_MOUSE_BUTTON_RIGHT && e.action == GLFW_PRESS) {
			// Right-clicking a read-only status display opens the module menu.
			if (ModuleWidget* mw = getAncestorOfType<ModuleWidget>()) {
				if (mw->module) {
					mw->createContextMenu();
					e.consume(this);
					return;
				}
			}
		}
		ui::TextField::onButton(e);
	}

	void onSelectKey(const SelectKeyEvent& e) override {
		// If this field was selected earlier, restore the module menu shortcut.
		bool menuKey = e.isKeyCommand(GLFW_KEY_ENTER, RACK_MOD_CTRL)
			|| e.isKeyCommand(GLFW_KEY_KP_ENTER, RACK_MOD_CTRL);
#if defined ARCH_MAC
		menuKey = menuKey || e.isKeyCommand(GLFW_KEY_ENTER, GLFW_MOD_CONTROL)
			|| e.isKeyCommand(GLFW_KEY_KP_ENTER, GLFW_MOD_CONTROL);
#endif
		if (e.action == GLFW_PRESS && menuKey) {
			APP->event->setSelectedWidget(NULL);
			if (ModuleWidget* mw = getAncestorOfType<ModuleWidget>())
				mw->createContextMenu();
			e.consume(this);
			return;
		}
		ui::TextField::onSelectKey(e);
	}
};


struct SGS308Widget : ModuleWidget {
	ReadOnlyTextField308* statusField = NULL;
	SGS308* mod = NULL;

	SGS308Widget(SGS308* module) {
		setModule(module);
		mod = module;
		setPanel(createPanel(asset::plugin(pluginInstance, "res/SGS308.svg")));

		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Horizontal channel bands (Chunk 8 redesign): creation order is the
		// locked tab order (per channel) and now matches panel order.
		for (int ch = 0; ch < 3; ch++) {
			float y1 = 52.f + ch * 84.f;
			float y2 = y1 + 40.f;
			addInput(createInputCentered<PJ301MPort>(Vec(45.f, y1), module, SGS308::audioInput(ch)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(120.f, y1), module, SGS308::gainParam(ch)));
			addOutput(createOutputCentered<PJ301MPort>(Vec(195.f, y1), module, ch * 4 + 0));
			addInput(createInputCentered<PJ301MPort>(Vec(270.f, y1), module, SGS308::followerInput(ch)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(345.f, y1), module, SGS308::sensParam(ch)));
			addParam(createParamCentered<RoundBlackKnob>(Vec(45.f, y2), module, SGS308::decayParam(ch)));
			addParam(createParamCentered<CKSS>(Vec(120.f, y2), module, SGS308::respParam(ch)));
			addOutput(createOutputCentered<PJ301MPort>(Vec(195.f, y2), module, ch * 4 + 1));
			addOutput(createOutputCentered<PJ301MPort>(Vec(270.f, y2), module, ch * 4 + 2));
			addOutput(createOutputCentered<PJ301MPort>(Vec(345.f, y2), module, ch * 4 + 3));
		}
		addOutput(createOutputCentered<PJ301MPort>(Vec(45.f, 308.f), module, SGS308::MIXED_PREAMP));
		addInput(createInputCentered<PJ301MPort>(Vec(120.f, 308.f), module, SGS308::EXPAND_IN));

		statusField = createWidget<ReadOnlyTextField308>(Vec(55.f, 352.f));
		statusField->box.size = Vec(330.f, 20.f);
		statusField->placeholder = "Overload status";
		if (module)
			statusField->setLockedText(module->getStatusText());
		addChild(statusField);
	}

	void step() override {
		ModuleWidget::step();
		if (statusField && mod) {
			std::string s = mod->getStatusText();
			if (s != statusField->lockedText)
				statusField->setLockedText(s);
		}
	}
};

Model* modelSGS308 = createModel<SGS308, SGS308Widget>("SGS308");
