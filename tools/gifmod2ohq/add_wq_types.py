#!/usr/bin/env python3
"""Add GIFMod's water-quality types to resources/gifmod_components.json.

gifmod_components.json is the source of truth and can be edited by hand; this
script only bootstraps the water-quality part (idempotent: it overwrites the
types and quantities it owns and leaves everything else alone).

GIFMod water quality (CMedium::getres_C / getres_Q, arma versions) in OHQ terms:

* Dissolved constituent: mass = (S + 0.001) * C.  Advection is upwind with
  Q_adv = Q + settling * vs * sgn(z0_s - z0_e) * A * (vsc_s + vsc_e) / 2, times
  the constituent's "mobile" factor; dispersion A * (D + dispersion) / d * dC.
* Sorbed on the soil matrix: mass = V * bulk_density * Cs, immobile; exchange
  k * f * (kd * C - Cs) * V * bulk_density (a GIFMod_Exchange reaction).
* Particle phases: mobile mass = max(S + kair * air, 1e-10) * G, attached
  phases rho * V * G (rho = particle bulk density, or the block's when 0).
  Phase transfer K * G * V (GIFMod_Exchange reactions).
* Constituent sorbed on a particle phase: X = G * CG per phase capacity, moves
  with that phase.
* Reactions: rate * stoichiometry * (S + 0.001) where "Conduct reactions" is on.
"""
import copy
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATH = ROOT / "resources" / "gifmod_components.json"
TINY = "0.0000000001"


def q(type_, **kw):
    d = {"type": type_}
    d.update(kw)
    return d


def string(desc, ask="true"):
    return q("string", description=desc, ask_user=ask, delegate="String", includeinoutput="false")


def exchange_params(t, of_desc):
    t["gifmod_of"] = string(of_desc)
    t["exchange_rate"] = q("value", description="Exchange rate", ask_user="true", default="0",
                           delegate="ValueBox", estimate="true")
    t["partitioning_coefficient"] = q("value", description="Partitioning coefficient (kd)", ask_user="true",
                                      default="0", delegate="ValueBox", estimate="true")


def common(conc_expr, capacity, description, icon, mobile_expr=None):
    """Quantities every GIFMod constituent-like type has."""
    t = {
        "type": "constituent",
        "typecategory": "Constituents",
        "description": description,
        "icon": {"filename": icon},
        "concentration": q("expression", expression=conc_expr, description="Concentration",
                           ask_user="true", role="copytoblocks", includeinoutput="true",
                           delegate="UnitBox", estimate="true", unit="g/m^3",
                           helptext="Initial concentration; during a run, mass over the phase's capacity."),
        "gifmod_capacity": q("expression", expression=capacity, description="Capacity",
                             ask_user="false", role="copytoblocks", includeinoutput="false"),
        "stoichiometric_constant": q("expression", description="Stoichiometric Constant", ask_user="true",
                                     role="copytoreactions", includeinoutput="false", delegate="expressionEditor"),
        "mass": q("balance", description="Mass", massbalance="true", flow="masstransfer",
                  inflow="inflow_loading,external_source", includeinoutput="true", ask_user="false",
                  role="copytoblocks", initial_value_expression="concentration*gifmod_capacity", unit="g"),
        "inflow_loading": q("expression", expression="inflow*inflow_concentration" if mobile_expr else "0",
                            description="Inflow loading", role="copytoblocks", includeinoutput="false",
                            ask_user="false"),
        "external_source": q("source", description="Build-up / external flux", ask_user="true",
                             role="copytoblocks", includeinoutput="false", delegate="ComboBox;Sources"),
    }
    if mobile_expr:
        t["inflow_concentration"] = q("timeseries", description="Inflow concentration", ask_user="true",
                                      role="copytoblocks", includeinoutput="false", delegate="Browser")
    return t


def settling(t, area=True):
    t["settling_velocity"] = q("value", description="Settling velocity", ask_user="true", default="0",
                               delegate="UnitBox", estimate="true", unit="m/day;m/s;cm/day;cm/s")
    t["double_exponential_settling"] = q("value", description="Double exponential settling (1 = yes, 0 = constant velocity)",
                                         ask_user="true", default="0", delegate="ValueBox")
    for k, d in (("r_hin", "Hindered zone settling parameter"), ("r_floc", "Flocculant zone settling parameter"),
                 ("x_min", "Minimum concentration for double exponential settling")):
        t[k] = q("value", description=d, ask_user="true", default="0", delegate="ValueBox", estimate="true")
    t["vs_coefficient"] = q(
        "expression", ask_user="false", role="copytoblocks", includeinoutput="false",
        description="Settling velocity factor",
        expression="(1-double_exponential_settling)+double_exponential_settling*_max(_exp((0-r_hin)*(concentration-x_min))-_exp((0-r_floc)*(concentration-x_min));0)")
    a = "*area" if area else ""
    t["settling_flow"] = q("expression", ask_user="false", role="copytolinks", includeinoutput="false",
                           description="Settling flow",
                           expression=f"settling*settling_velocity*_sgn(bottom_elevation.s-bottom_elevation.e){a}*0.5*(vs_coefficient.s+vs_coefficient.e)")


def main():
    d = json.loads(PATH.read_text())

    # --- blocks and links -------------------------------------------------
    for name, t in d.items():
        if not isinstance(t, dict) or not name.startswith("GIFMod_"):
            continue
        if t.get("type") == "block":
            t["perform_rxn"] = q("value", description="Conduct reactions (1 = yes, 0 = no)", ask_user="true",
                                 default="1", delegate="ValueBox", includeinoutput="false")
            t["gifmod_unit"] = q("expression", expression="1", ask_user="false", includeinoutput="false")
            t["gifmod_rxn_capacity"] = q("expression", expression="(Storage+0.001)*perform_rxn",
                                         ask_user="false", includeinoutput="false")
            air = "_pos(volume*theta_s-Storage)" if name == "GIFMod_Soil" else "0"
            t["gifmod_air_content"] = q("expression", expression=air, ask_user="false", includeinoutput="false")
            t["gifmod_velocity"] = q("expression", expression="gifmod_link_velocity.m", ask_user="false",
                                     includeinoutput="false",
                                     description="Largest |Q|/A over the block's connectors (GIFMod's block velocity)")
        elif t.get("type") == "link":
            t["settling"] = q("value", description="Settling (1 = yes, 0 = no)", ask_user="true", default="0",
                              delegate="ValueBox", includeinoutput="false")
            t["gifmod_dispersion"] = q("value", description="Dispersion coefficient added to diffusion",
                                       ask_user="false", default="0", includeinoutput="false")
            t["gifmod_link_velocity"] = q("expression", expression="_abs(flow)/(area+" + TINY + ")",
                                          ask_user="false", includeinoutput="false")

    # --- dissolved constituent --------------------------------------------
    c = common("mass/gifmod_capacity", "Storage+0.001", "GIFMod constituent (dissolved)", "constituent.png",
               mobile_expr=True)
    settling(c)
    c["diffusion_coefficient"] = q("value", description="Diffusion coefficient", ask_user="true", default="0",
                                   delegate="UnitBox", estimate="true", unit="m^2/day;m^2/s")
    c["mobile"] = q("value", description="Mobile (1 = yes, 0 = no)", ask_user="true", default="1",
                    delegate="ValueBox")
    c["exchange_rate_factor"] = q("value", description="Exchange rate factor", ask_user="true", default="1",
                                  delegate="ValueBox", estimate="true")
    c["exchange_rate_factor_expression"] = string("Exchange rate factor, GIFMod expression (overrides the value)")
    c["masstransfer"] = q("expression", role="copytolinks", ask_user="false", includeinoutput="true",
                          description="Mass transfer rate", unit="g/day",
                          expression="mobile*((flow+settling_flow)*(_hsd(flow+settling_flow)*concentration.s+(1-_hsd(flow+settling_flow))*concentration.e)+area*(diffusion_coefficient+gifmod_dispersion)/(length+" + TINY + ")*(concentration.s-concentration.e))")
    d["GIFMod_Constituent"] = c

    # --- sorbed on the soil matrix -----------------------------------------
    s = common("mass/gifmod_capacity", "volume*bulk_density+" + TINY, "GIFMod constituent sorbed on the soil",
               "immobile_constituent.png")
    s["masstransfer"] = q("expression", expression="0", role="copytolinks", ask_user="false", includeinoutput="false")
    exchange_params(s, "Dissolved constituent it exchanges with")
    d["GIFMod_Sorbed"] = s

    # --- particles ----------------------------------------------------------
    mobile_cap = "_max(Storage+air_partitioning*gifmod_air_content;" + TINY + ")"
    attached_cap = "(particle_bulk_density+_hsd(0.0000001-particle_bulk_density)*bulk_density)*volume+" + TINY

    def particle_params(t):
        t["air_partitioning"] = q("value", description="Partitioning coefficient to air-water interface",
                                  ask_user="true", default="0", delegate="ValueBox", estimate="true")
        t["particle_bulk_density"] = q("value", description="Medium bulk density (0 = the block's)",
                                       ask_user="true", default="0", delegate="ValueBox", estimate="true")

    pm = common("mass/gifmod_capacity", mobile_cap, "GIFMod particle, mobile phase", "Particle.png", mobile_expr=True)
    settling(pm)
    particle_params(pm)
    pm["diffusion_coefficient"] = q("value", description="Diffusion coefficient", ask_user="true", default="0",
                                    delegate="UnitBox", estimate="true", unit="m^2/day;m^2/s")
    pm["particle_dispersivity"] = q("value", description="Dispersivity", ask_user="true", default="0",
                                    delegate="UnitBox", estimate="true", unit="m")
    pm["phases"] = q("value", description="Phases (1 single, 2 dual, 3 triple)", ask_user="true", default="1",
                     delegate="ValueBox")
    for k, dd in (("irrevcolfraction", "Irreversible collection fraction"), ("specsurfarea", "Specific surface area"),
                  ("attachmenteff", "Attachment efficiency"), ("collectioneff", "Collection efficiency"),
                  ("gmax", "Saturation attachment concentration"), ("releasecoeff", "Release rate coefficient"),
                  ("critvel", "Critical velocity for release")):
        pm[k] = q("value", description=dd, ask_user="true", default="0", delegate="ValueBox", estimate="true")
    pm["gifmod_particle"] = string("GIFMod particle")
    pm["masstransfer"] = q("expression", role="copytolinks", ask_user="false", includeinoutput="true",
                           description="Mass transfer rate", unit="g/day",
                           expression="(flow+settling_flow)*(_hsd(flow+settling_flow)*concentration.s+(1-_hsd(flow+settling_flow))*concentration.e)+area*(diffusion_coefficient+particle_dispersivity*gifmod_link_velocity)/(length+" + TINY + ")*(concentration.s-concentration.e)")
    d["GIFMod_Particle_Mobile"] = pm

    pa = common("mass/gifmod_capacity", attached_cap, "GIFMod particle, attached phase", "Particle.png")
    particle_params(pa)
    pa["masstransfer"] = q("expression", expression="0", role="copytolinks", ask_user="false", includeinoutput="false")
    pa["gifmod_particle"] = string("GIFMod particle")
    pa["gifmod_phase"] = string("Phase (attached, ir_attached or r_attached)")
    d["GIFMod_Particle_Attached"] = pa

    # --- constituent sorbed on a particle phase ------------------------------
    sm = common("mass/gifmod_capacity", mobile_cap, "GIFMod constituent sorbed on mobile particles",
                "constituent.png")   # GIFMod has no inflow of particle-bound constituents
    settling(sm, area=False)   # GIFMod's getres_Q leaves out A in this settling term
    particle_params(sm)
    sm["diffusion_coefficient"] = q("value", description="Particle diffusion coefficient", ask_user="true",
                                    default="0", delegate="UnitBox", estimate="true", unit="m^2/day;m^2/s")
    sm["particle_dispersivity"] = q("value", description="Particle dispersivity", ask_user="true", default="0",
                                    delegate="UnitBox", estimate="true", unit="m")
    sm["masstransfer"] = q("expression", role="copytolinks", ask_user="false", includeinoutput="true",
                           description="Mass transfer rate", unit="g/day",
                           expression="(flow+settling_flow)*(_hsd(flow+settling_flow)*concentration.s+(1-_hsd(flow+settling_flow))*concentration.e)+area*(diffusion_coefficient+particle_dispersivity*gifmod_link_velocity)/(length+" + TINY + ")*(concentration.s-concentration.e)")
    exchange_params(sm, "Dissolved constituent it exchanges with")
    sm["gifmod_particle"] = string("GIFMod particle")
    d["GIFMod_Sorbed_Mobile_Particle"] = sm

    sa = common("mass/gifmod_capacity", attached_cap, "GIFMod constituent sorbed on attached particles",
                "immobile_constituent.png")
    particle_params(sa)
    sa["masstransfer"] = q("expression", expression="0", role="copytolinks", ask_user="false", includeinoutput="false")
    exchange_params(sa, "Dissolved constituent it exchanges with")
    sa["gifmod_particle"] = string("GIFMod particle")
    sa["gifmod_phase"] = string("Phase (attached, ir_attached or r_attached)")
    d["GIFMod_Sorbed_Attached_Particle"] = sa

    # --- reactions ------------------------------------------------------------
    d["GIFMod_Reaction"] = {
        "type": "Reaction", "typecategory": "Reactions", "description": "GIFMod process",
        "normalizing_quantity": "gifmod_rxn_capacity", "icon": {"filename": "reaction.png"},
        "rate_expression": q("expression", description="Rate expression", ask_user="true",
                             delegate="expressionEditor"),
    }
    d["GIFMod_Exchange"] = {
        "type": "Reaction", "typecategory": "Reactions",
        "description": "Sorption exchange or particle phase transfer, made from the GIFMod objects when the model runs",
        "normalizing_quantity": "gifmod_unit", "icon": {"filename": "reaction.png"},
        "rate_expression": q("expression", description="Rate expression", ask_user="true",
                             delegate="expressionEditor"),
    }

    # --- sources: build-up and external flux ------------------------------------
    def src(desc, coeff, params):
        t = {"type": "source", "typecategory": "Sources", "description": desc, "icon": {"filename": "build_up.png"},
             "coefficient": q("expression", expression=coeff, ask_user="false", includeinoutput="false")}
        for k, (dd, dflt) in params.items():
            t[k] = q("value", description=dd, ask_user="true", default=dflt, delegate="ValueBox", estimate="true")
        return t

    d["GIFMod_Buildup_Linear"] = src("GIFMod build-up, linear", "accumulation_rate*volume",
                                     {"accumulation_rate": ("Accumulation rate", "0")})
    d["GIFMod_Buildup_Exponential"] = src("GIFMod build-up, exponential",
                                          "(accumulation_rate-accumulation_rate*concentration/(saturation+" + TINY + "))*volume",
                                          {"accumulation_rate": ("Accumulation rate", "0"), "saturation": ("Saturation", "1")})
    d["GIFMod_Flux_Constant_Rate"] = src("GIFMod external flux, constant rate",
                                         "coefficient_value*(saturation-concentration)*Storage",
                                         {"coefficient_value": ("Coefficient", "0"), "saturation": ("Saturation", "0")})
    d["GIFMod_Flux_Constant_Influx"] = src("GIFMod external flux, constant influx", "coefficient_value*Storage",
                                           {"coefficient_value": ("Coefficient", "0")})
    d["GIFMod_Flux_Soil"] = src("GIFMod external flux, soil",
                                "coefficient_value*_pos(theta_s-theta)*(saturation-concentration)*volume",
                                {"coefficient_value": ("Coefficient", "0"), "saturation": ("Saturation", "0")})
    d["GIFMod_Flux_Free_Surface"] = src(
        "GIFMod external flux, free surface",
        "coefficient_value*(gifmod_velocity^velocity_exponent)*((head-bottom_elevation)^depth_exponent)*(saturation-concentration)*Storage",
        {"coefficient_value": ("Coefficient", "0"), "saturation": ("Saturation", "0"),
         "velocity_exponent": ("Velocity exponent", "0"), "depth_exponent": ("Depth exponent", "0")})

    # More evapotranspiration models (GIFMod Evaporation.cpp), built on the
    # Penman type's climate terms. Rates are per unit area, negative = loss.
    pen = d["GIFMod_ET_Penman"]
    def et(desc, rate, extra):
        t = copy.deepcopy(pen)
        t["description"] = desc
        t["rate"]["expression"] = rate
        for k, (label, default) in extra.items():
            t[k] = {"type": "value", "description": label, "ask_user": "true", "includeinoutput": "false",
                    "delegate": "ValueBox", "default": default, "estimate": "true"}
        return t
    # The soil-moisture stress factor depends on the receiving block, but OHQ
    # evaluates only a source's "coefficient" in the receiving block's context.
    # So the rate here is the unstressed rate and the app's run preparation
    # (gifmodui.cpp, PrepareForRun) writes
    #   coefficient = area*_max(_min((et_moisture-wilting_point)/(field_capacity-wilting_point);1);0)
    # with this source's numbers filled in (head instead of et_moisture for the
    # suction model). et_moisture is GIFMod's f[10]: S/V for soil and Darcy
    # blocks, S/(S+1e-5*A) for the others.
    transp = "coefficient_wind*wind*(1-humidity)*e_s"
    stress_note = " The moisture stress factor is applied through the coefficient when the GIFMod app runs or exports the model."
    d["GIFMod_ET_Transpiration_Moisture"] = et(
        "GIFMod transpiration based on moisture content." + stress_note, "0-(%s)" % transp,
        {"wilting_point": ("Wilting point water content", "0"), "field_capacity": ("Field capacity moisture content", "1")})
    d["GIFMod_ET_Transpiration_Suction"] = et(
        "GIFMod transpiration based on matric potential." + stress_note, "0-(%s)" % transp,
        {"wilting_point": ("Wilting point matric potential", "0"), "field_capacity": ("Field capacity matric potential", "1")})
    fao = et("GIFMod FAO-56 evapotranspiration." + stress_note,
             "0-((((coefficient_light*Delta)/(Delta+psychrometric_constant))*Er)"
             "+((psychrometric_constant/(psychrometric_constant+Delta))*Ea))*crop_coefficient*86400",
             {"wilting_point": ("Wilting point water content", "0"), "field_capacity": ("Field capacity moisture content", "1")})
    fao["crop_coefficient"] = {"type": "timeseries", "description": "FAO-56 single crop coefficient (by date)",
                               "ask_user": "true", "delegate": "Browser", "includeinoutput": "true"}
    d["GIFMod_ET_FAO_56"] = fao
    for bt in ("Soil", "Darcy", "Pond", "Storage", "Catchment", "Stream", "Plant"):
        t = d.get("GIFMod_" + bt)
        if not t or "Storage" not in t:
            continue
        expr = "Storage/volume" if bt in ("Soil", "Darcy") else \
            "_max(Storage;0)/(_max(Storage;0)+(0.00001*area))"
        t["et_moisture"] = {"type": "expression", "description": "Moisture seen by evapotranspiration (GIFMod f[10])",
                            "expression": expr, "ask_user": "false", "includeinoutput": "false"}

    # One icon per evapotranspiration model (resources/Icons/GIFMod_ET_<model>.png).
    for k in [k for k in d if k.startswith("GIFMod_ET_")]:
        d[k]["icon"] = {"filename": k + ".png"}

    # Inverse modeling: OHQ's Observation, tagged with the GIFMod experiment
    # whose run it is compared with.
    main = json.loads((PATH.parent.parent / "external/OpenHydroQual/resources/main_components.json").read_text())
    obs = copy.deepcopy(main["Observation"])
    obs["description"] = "GIFMod observation"
    obs["gifmod_experiment"] = {"description": "Experiment", "type": "string", "ask_user": "true",
                                "delegate": "String", "default": "All experiments"}
    obs["gifmod_std_group"] = {"description": "Standard deviation group", "type": "string",
                               "ask_user": "true", "delegate": "String"}
    d["GIFMod_Observation"] = obs

    PATH.write_text(json.dumps(d, indent=1, ensure_ascii=False) + "\n")
    print("water-quality and observation types written to", PATH)


if __name__ == "__main__":
    sys.exit(main())
