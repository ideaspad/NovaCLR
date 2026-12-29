    // Annuities use signed cash flows. The beginning-of-period form multiplies
    // the payment stream by 1 + rate, leaving the principal untouched.
    static double annuity_value(double rate, double periods, double payment, double present, bool advance) {
        if (rate == 0) return -present - periods * payment;
        const auto factor = std::pow(1.0 + rate, periods);
        return -present * factor - payment * (advance ? 1.0 + rate : 1.0) * ((factor - 1.0) / rate);
    }

    static double installment(double rate, double periods, double present, double future, bool advance) {
        if (periods == 0) argument_error();
        if (rate == 0) return -(present + future) / periods;
        const auto factor = std::pow(1.0 + rate, periods);
        return -(present * factor + future) * rate / ((advance ? 1.0 + rate : 1.0) * (factor - 1.0));
    }

    static double periods_required(double rate, double payment, double present, double future, bool advance) {
        if (rate <= -1.0) argument_error();
        if (rate == 0) {
            if (payment == 0) argument_error();
            return -(present + future) / payment;
        }
        const auto adjusted = payment * (advance ? 1.0 + rate : 1.0) / rate;
        const auto numerator = adjusted - future;
        const auto denominator = adjusted + present;
        if (numerator == 0 || denominator == 0 || (numerator < 0) != (denominator < 0))
            argument_error();
        return (std::log(std::abs(numerator)) - std::log(std::abs(denominator))) / std::log(1.0 + rate);
    }

    // Solve for a zero of the terminal balance by the secant method. Constrain
    // the iteration count and fail rather than returning an unconverged result.
    static double yield_rate(double periods, double payment, double present, double future,
                             bool advance, double guess) {
        if (periods <= 0) argument_error();
        const auto residual = [&](double rate) {
            return future - annuity_value(rate, periods, payment, present, advance);
        };
        double x = guess;
        double y = residual(x);
        double next = y > 0 ? x / 2.0 : x * 2.0;
        for (unsigned i = 0; i < 40; ++i) {
            double value = residual(next);
            if (value == y) {
                next += 0.00001;
                value = residual(next);
                if (value == y) argument_error();
            }
            const auto candidate = next - (next - x) * value / (value - y);
            if (std::abs(residual(candidate)) < 0.0000001) return candidate;
            x = next;
            y = value;
            next = candidate;
        }
        argument_error();
    }

    static double depreciation(const Method& method, const double* p) {
        const auto cost = p[0], salvage = p[1], life = p[2], period = p[3];
        if (method.name == "SLN") {
            if (life == 0) argument_error();
            return (cost - salvage) / life;
        }
        if (life <= 0 || period <= 0 || period > life || salvage < 0) argument_error();
        if (method.name == "SYD") return (cost - salvage) * (life - period + 1.0) * 2.0 / (life * (life + 1.0));
        if (p[4] <= 0) argument_error();
        if (cost <= 0) return 0;
        const auto rate = p[4] / life;
        if (period <= 1.0) return std::min(cost - salvage, cost * rate);
        const auto decay = std::pow(1.0 - rate, period - 1.0);
        const auto remaining = cost * decay;
        const auto amount = std::min(cost * p[4] / life * decay, remaining - salvage);
        return amount < 0 ? 0 : amount;
    }

    static Number double_number(double value) {
        uint64_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return {Kind::F64, bits};
    }

    static Number financial(const Method& method, const std::vector<Number>& args) {
        double p[6]{};
        if (args.size() > std::size(p)) unsupported();
        bool advance = false;
        for (size_t i = 0; i < args.size(); ++i) {
            if (args[i].kind == Kind::I32) advance = args[i].bits != 0;
            else std::memcpy(&p[i], &args[i].bits, sizeof(double));
        }
        const auto a = p[0], b = p[1], c = p[2], d = p[3];
        if (method.name == "FV") return double_number(annuity_value(a, b, c, d, advance));
        if (method.name == "PV") {
            if (a == 0) return double_number(-d - c * b);
            const auto factor = std::pow(1.0 + a, b);
            return double_number(-(d + c * (advance ? 1.0 + a : 1.0) * (factor - 1.0) / a) / factor);
        }
        if (method.name == "Pmt") return double_number(installment(a, b, c, d, advance));
        if (method.name == "IPmt" || method.name == "PPmt") {
            if (b <= 0 || b > c) argument_error();
            const auto payment = installment(a, c, d, p[4], advance);
            const auto interest = advance && b == 1.0 ? 0.0 :
                annuity_value(a, b - 1.0, payment, d, advance) * a / (advance ? 1.0 + a : 1.0);
            return double_number(method.name == "IPmt" ? interest : payment - interest);
        }
        if (method.name == "NPer") return double_number(periods_required(a, b, c, d, advance));
        if (method.name == "Rate") return double_number(yield_rate(a, b, c, d, advance, p[5]));
        return double_number(depreciation(method, p));
    }
